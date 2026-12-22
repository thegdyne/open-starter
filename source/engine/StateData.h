#pragma once

#include <juce_core/juce_core.h>
#include <cstdint>
#include <span>
#include <vector>

// A capsule's own data saved with a project (a frozen buffer's audio, say), after the state's XML:
// the tag "RLDT", the size, then the data, compressed. A state without it, or from before it, has
// none; one whose data is damaged is loaded without it.
namespace engine
{
inline constexpr std::uint32_t dataTag = 0x54444c52;   // "RLDT"

// The XML's part of a state, as AudioProcessor::copyXmlToBinary writes it: a magic number, the
// text's length, the text and a zero.
inline std::size_t xmlPartOf (const void* state, std::size_t size)
{
    if (size < 9)
        return size;
    const auto* bytes = static_cast<const std::uint8_t*> (state);
    const auto length = static_cast<std::size_t> (juce::ByteOrder::littleEndianInt (bytes + 4));
    return std::min (size, length + 9);
}

inline void appendData (juce::MemoryBlock& state, std::span<const std::uint8_t> data)
{
    if (data.empty())
        return;
    juce::MemoryBlock packed;
    {
        juce::MemoryOutputStream to (packed, false);
        juce::GZIPCompressorOutputStream zip (to, 3);
        zip.write (data.data(), data.size());
    }
    juce::MemoryOutputStream out (state, true);
    out.writeInt (static_cast<int> (dataTag));
    out.writeInt64 (static_cast<juce::int64> (packed.getSize()));
    out.write (packed.getData(), packed.getSize());
}

inline std::vector<std::uint8_t> dataAfter (const void* state, std::size_t size)
{
    const auto from = xmlPartOf (state, size);
    if (size < from + 12)
        return {};
    const auto* bytes = static_cast<const std::uint8_t*> (state) + from;
    if (juce::ByteOrder::littleEndianInt (bytes) != dataTag)
        return {};
    const auto packed = static_cast<std::size_t> (juce::ByteOrder::littleEndianInt64 (bytes + 4));
    if (packed > size - from - 12)
        return {};
    juce::MemoryInputStream in (bytes + 12, packed, false);
    juce::GZIPDecompressorInputStream unzip (in);
    juce::MemoryBlock out;
    juce::MemoryOutputStream to (out, false);
    if (to.writeFromInputStream (unzip, -1) < 0)
        return {};
    to.flush();
    const auto* begin = static_cast<const std::uint8_t*> (out.getData());
    return { begin, begin + out.getSize() };
}
}
