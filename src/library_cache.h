#pragma once
#import <Foundation/Foundation.h>
int detroit_library_cache_wanted(void);
// The library that `compile` would make from the descriptor (an MTL4LibraryDescriptor), from the file if it is there.
id detroit_library(id compiler, id descriptor, id (^compile)(void));
