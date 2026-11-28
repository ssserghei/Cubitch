#pragma once
#include <stdint.h>
#include <functional>

struct Fat { uint32_t part, fat, data, root, spc, fatSz; bool ok; };
struct Entry { char name[64]; uint8_t attr; uint32_t clus, size; };
typedef std::function<bool(const Entry &)> DirCb;
