set(SOURCES DatabaseBackend.cpp
            LibraryManager.cpp
            MediaPath.cpp)

set(HEADERS DatabaseBackend.h
            ILibraryBackend.h
            LibraryManager.h
            LibraryNode.h
            MediaPath.h)

core_add_library(library)
