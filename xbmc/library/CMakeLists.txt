set(SOURCES AddonBackend.cpp
            AddonBackends.cpp
            DatabaseBackend.cpp
            LibraryChanges.cpp
            LibraryManager.cpp
            MediaPath.cpp)

set(HEADERS AddonBackend.h
            AddonBackends.h
            DatabaseBackend.h
            ILibraryBackend.h
            LibraryChanges.h
            LibraryManager.h
            LibraryNode.h
            MediaPath.h)

core_add_library(library)
