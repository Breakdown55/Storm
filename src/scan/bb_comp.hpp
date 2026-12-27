#ifndef BB_COMP_HPP
#define BB_COMP_HPP

// includes

#include <string>
#include <vector>

#include "bb_index.hpp"
#include "common.hpp"
#include "libmy.hpp"

// Storm, 2026-12-22: optional read-only mapping for large table sets.
#ifdef MAP_TABLES
struct MappedBytes {
   const uint8 * bytes = nullptr;
   size_t length = 0;

   MappedBytes() = default;
   MappedBytes(const MappedBytes &) = delete;
   MappedBytes & operator=(const MappedBytes &) = delete;
   ~MappedBytes();

   size_t size() const { return length; }
   uint8 operator[](size_t i) const { return bytes[i]; }
   void open(const std::string & path);
};
#endif

namespace bb {

// types

class Index_ { // "Index" is already taken

private:

   Index m_size;
#ifdef MAP_TABLES
   MappedBytes m_table;
#else
   std::vector<uint8> m_table;
#endif
   std::vector<Index> m_index;
   std::vector<Index> m_page;

public:

   void load (const std::string & file_name, Index size);

   Index size        ()          const { return m_size; }
   int   operator [] (Index pos) const;
};

// functions

void comp_init ();

} // namespace bb

#endif // !defined BB_COMP_HPP
