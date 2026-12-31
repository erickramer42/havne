#ifndef ECUIO_FILE_PTR_H
#define ECUIO_FILE_PTR_H

#include <cstdio>
#include <memory>

namespace ecuio_files {

struct file_closer {
    void operator()(FILE* f) const { (void)std::fclose(f); }
};
using file_ptr = std::unique_ptr<FILE, file_closer>;

}

#endif
