// includes

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "bb_comp.hpp"
#include "common.hpp"
#include "libmy.hpp"
#include "util.hpp"

// Storm shares the compressed files across Windows processes. Keep the
// search mapping cold while building the two levels of the lookup index.
#ifdef MAP_TABLES
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

MappedBytes::~MappedBytes() {
   if (bytes) UnmapViewOfFile(bytes);
}

void MappedBytes::open(const std::string & path) {
   HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
   if (file == INVALID_HANDLE_VALUE)
      throw std::runtime_error("Cannot open " + path);

   LARGE_INTEGER size;
   if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > UINT32_MAX) {
      CloseHandle(file);
      throw std::runtime_error("Invalid table size for " + path);
   }
   HANDLE mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
   CloseHandle(file);
   if (!mapping) throw std::runtime_error("Cannot map " + path);

   auto view = static_cast<const uint8 *>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
   CloseHandle(mapping);
   if (!view) throw std::runtime_error("Cannot read mapping for " + path);
   if (bytes) UnmapViewOfFile(bytes);
   bytes = view;
   length = size_t(size.QuadPart);
}
#endif

namespace bb {

// constants

const int RLE_Size {255 / 3};

const Index Block_Size {1 << 8};
constexpr unsigned Page_Shift = 16;

// variables

static Index RLE[RLE_Size + 1];

static int Code_Value[256];
static Index Code_Length[256];

// functions

void comp_init() {

   for (int i = 0; i < RLE_Size; i++) {
      RLE[i] = ml::round(std::pow(1.2, double(i)));
   }

   for (int byte = 0; byte < 256; byte++) {
      Code_Value[byte]  = byte % 3;
      Code_Length[byte] = RLE[byte / 3];
   }
}

void Index_::load(const std::string & file_name, Index size) {

   std::ifstream file(file_name, std::ios::binary);

   if (!file) {
      std::cerr << "unable to open file \"" << file_name << "\"" << std::endl;
      std::exit(EXIT_FAILURE);
   }

   m_size = size;
#ifdef MAP_TABLES
   m_table.open(file_name);
#else
   load_file(m_table, file);
#endif

   // create index table for on-line decompression

   Index table_size = Index(m_table.size());
   Index index_size = table_size / Block_Size + (table_size % Block_Size != 0);

   m_index.clear();
   m_index.reserve(index_size + 1);

   // Only search probes need the permanent mapping. Index from a small
   // buffer so startup doesn't fault in every page of the six-piece set.
   uint64 pos = 0;
   auto index_blocks = [&](const uint8 * bytes, Index count) {
      for (Index i = 0; i < count;) {
         m_index.push_back(Index(pos));
         Index next = std::min(i + Block_Size, count);
         for (; i < next; ++i)
            pos += Code_Length[bytes[i]];
      }
   };
#ifdef MAP_TABLES
   constexpr Index Buffer_Size = 1024 * Block_Size;
   std::vector<uint8> buffer(Buffer_Size);
   for (Index left = table_size; left > 0;) {
      Index count = std::min(left, Buffer_Size);
      if (!file.read(reinterpret_cast<char *>(buffer.data()), count))
         throw std::runtime_error("Cannot read table " + file_name);
      index_blocks(buffer.data(), count);
      left -= count;
   }
#else
   index_blocks(m_table.data(), table_size);
#endif

   if (pos != m_size) {
      std::cerr << "unmatched uncompressed size: " << file_name << ": " << m_size << " -> " << pos << std::endl;
      std::exit(EXIT_FAILURE);
   }

   assert(Index(m_index.size()) == index_size);
   m_index.push_back(m_size);

   // Each page covers 65,536 uncompressed positions. Store the block
   // containing the first position, even if a long run spans many pages.
   m_page.clear();
   if (m_size == 0) return;
   const Index pages = 1 + ((m_size - 1) >> Page_Shift);
   m_page.reserve(pages + 1);
   Index block = 0;
   for (Index page = 0; page < pages; ++page) {
      const Index start = page << Page_Shift;
      while (block + 1 < index_size && m_index[block + 1] <= start)
         ++block;
      m_page.push_back(block);
   }
   m_page.push_back(index_size - 1);
}

int Index_::operator[](Index pos) const {

   assert(pos < m_size);

   // find the compressed block using the index table

   const Index page = pos >> Page_Shift;
   Index low = m_page[page];
   Index high = m_page[page + 1];
   assert(low <= high);

   while (low < high) {

      Index mid = (low + high + 1) / 2;
      assert(mid > low && mid <= high);

      if (m_index[mid] <= pos) {
         low = mid;
         assert(low <= high);
      } else {
         high = mid - 1;
         assert(low <= high);
      }
   }

   assert(low == high);
   assert(m_index[low] <= pos);
   assert(m_index[low + 1] > pos);

   // find the value using on-line RLE

   assert(pos >= m_index[low]);
   pos -= m_index[low];

   Index i = low * Block_Size;
   const Index end = i + std::min(Block_Size, Index(m_table.size()) - i);
   // Skip eight runs at a time, then decode only the group containing
   // the requested position. The final block may be shorter than eight.
   while (end - i >= 8) {
      Index span = 0;
#pragma GCC unroll 8
      for (int j = 0; j < 8; ++j)
         span += Code_Length[m_table[i + j]];
      if (pos < span) break;
      pos -= span;
      i += 8;
   }
   for (; i < end; ++i) {
      const int byte = m_table[i];
      const Index len = Code_Length[byte];
      if (pos < len) return Code_Value[byte];
      pos -= len;
   }
   throw std::runtime_error("Position outside compressed block");
}

} // namespace bb
