#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Reads x64 four-level page tables through a caller-provided physical reader.
// The physical reader must copy exactly the requested number of bytes on success.
class PageTableWalker final {
public:
    enum class Error {
        None,
        InvalidArgument,
        NonCanonicalAddress,
        AddressOverflow,
        EntryNotPresent,
        ReservedBits,
        PhysicalReadFailed
    };

    struct Failure {
        Error error = Error::None;
        std::uint64_t virtualAddress = 0;
        unsigned level = 0;
    };

    struct Translation {
        std::uint64_t physicalAddress = 0;
        std::uint64_t pageSize = 0;
    };

    static constexpr std::uint64_t kPageSize = 0x1000;

    static bool isCanonical(std::uint64_t address) noexcept {
        return address <= 0x00007FFFFFFFFFFFull || address >= 0xFFFF800000000000ull;
    }

    template <typename PhysicalReader>
    static bool translate(std::uint64_t cr3, std::uint64_t virtualAddress,
                          PhysicalReader& readPhysical, Translation& result, Failure& failure) {
        result = {};
        failure = {};
        if ((cr3 & kPhysicalPageMask) == 0) return fail(failure, Error::InvalidArgument, virtualAddress, 4);
        if (!isCanonical(virtualAddress))
            return fail(failure, Error::NonCanonicalAddress, virtualAddress, 4);

        std::uint64_t table = cr3 & kPhysicalPageMask;
        const unsigned shifts[] = {39, 30, 21, 12};
        for (unsigned index = 0; index < 4; ++index) {
            const unsigned level = 4 - index;
            const std::uint64_t entryAddress = table + (((virtualAddress >> shifts[index]) & 0x1ffull) * 8);
            std::uint64_t entry = 0;
            if (!readPhysical(entryAddress, &entry, sizeof(entry)))
                return fail(failure, Error::PhysicalReadFailed, virtualAddress, level);
            if ((entry & 1) == 0) return fail(failure, Error::EntryNotPresent, virtualAddress, level);
            if (level == 4 && (entry & 0x80) != 0)
                return fail(failure, Error::ReservedBits, virtualAddress, level);

            if (level == 3 && (entry & 0x80) != 0) {
                if ((entry & 0x3fffe000ull) != 0)
                    return fail(failure, Error::ReservedBits, virtualAddress, level);
                result.pageSize = 0x40000000ull;
                result.physicalAddress = (entry & 0x000fffffc0000000ull) |
                    (virtualAddress & (result.pageSize - 1));
                return true;
            }
            if (level == 2 && (entry & 0x80) != 0) {
                if ((entry & 0x1fe000ull) != 0)
                    return fail(failure, Error::ReservedBits, virtualAddress, level);
                result.pageSize = 0x200000ull;
                result.physicalAddress = (entry & 0x000fffffffe00000ull) |
                    (virtualAddress & (result.pageSize - 1));
                return true;
            }
            table = entry & kPhysicalPageMask;
            if (level == 1) {
                result.pageSize = kPageSize;
                result.physicalAddress = table | (virtualAddress & (kPageSize - 1));
                return true;
            }
            if (table == 0) return fail(failure, Error::EntryNotPresent, virtualAddress, level);
        }
        return fail(failure, Error::InvalidArgument, virtualAddress, 0);
    }

    template <typename PhysicalReader>
    static bool read(std::uint64_t cr3, std::uint64_t virtualAddress, void* destination,
                     std::size_t length, PhysicalReader& readPhysical,
                     std::size_t& bytesRead, Failure& failure) {
        bytesRead = 0;
        failure = {};
        if (destination == nullptr || length == 0)
            return fail(failure, Error::InvalidArgument, virtualAddress, 0);
        if (length - 1 > UINT64_MAX - virtualAddress)
            return fail(failure, Error::AddressOverflow, virtualAddress, 0);
        const std::uint64_t endAddress = virtualAddress + length - 1;
        if (!isCanonical(virtualAddress) || !isCanonical(endAddress) ||
            ((virtualAddress <= 0x00007FFFFFFFFFFFull) !=
             (endAddress <= 0x00007FFFFFFFFFFFull)))
            return fail(failure, Error::NonCanonicalAddress, virtualAddress, 0);

        auto* output = static_cast<std::uint8_t*>(destination);
        while (bytesRead < length) {
            Translation mapping{};
            if (!translate(cr3, virtualAddress + bytesRead, readPhysical, mapping, failure)) return false;
            const std::uint64_t offset = (virtualAddress + bytesRead) & (mapping.pageSize - 1);
            std::size_t available = std::min<std::size_t>(length - bytesRead,
                static_cast<std::size_t>(mapping.pageSize - offset));
            std::uint64_t physical = mapping.physicalAddress;
            while (available != 0) {
                const std::size_t chunk = std::min(available,
                    static_cast<std::size_t>(kPageSize - (physical & (kPageSize - 1))));
                if (!readPhysical(physical, output + bytesRead, chunk))
                    return fail(failure, Error::PhysicalReadFailed,
                        virtualAddress + bytesRead, 0);
                bytesRead += chunk;
                physical += chunk;
                available -= chunk;
            }
        }
        return true;
    }

private:
    static constexpr std::uint64_t kPhysicalPageMask = 0x000ffffffffff000ull;

    static bool fail(Failure& failure, Error error, std::uint64_t virtualAddress,
                     unsigned level) noexcept {
        failure = {error, virtualAddress, level};
        return false;
    }
};
