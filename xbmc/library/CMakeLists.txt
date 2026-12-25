set(SOURCES AddonBackend.cpp
            AddonBackends.cpp
            AllItems.cpp
            DatabaseBackend.cpp
            LibraryCategories.cpp
            LibraryChanges.cpp
            LibraryCredits.cpp
            LibraryManager.cpp
            LibraryPresentation.cpp
            LibraryRecord.cpp
            LibraryRelated.cpp
            LibrarySortOptions.cpp
            LibraryTotals.cpp
            LibraryVariants.cpp
            ListingCache.cpp
            MediaPath.cpp)

set(HEADERS AddonBackend.h
            AddonBackends.h
            AllItems.h
            DatabaseBackend.h
            ILibraryBackend.h
            LibraryCategories.h
            LibraryChanges.h
            LibraryCredits.h
            LibraryManager.h
            LibraryNode.h
            LibraryPresentation.h
            LibraryRecord.h
            LibraryRelated.h
            LibrarySortOptions.h
            LibraryTotals.h
            LibraryVariants.h
            ListingCache.h
            MediaPath.h
            PlaybackOption.h)

core_add_library(library)
