#include "FontDecompressor.h"

#include <Arduino.h>
#include <FontAlloc.h>  // PSRAM-preferring font allocator (fiFontMalloc/Free)
#include <Logging.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

// Decompressed-glyph page slots and the hot-group buffers are placed in PSRAM
// when the board has it (fiFontMalloc), falling back to the internal heap
// otherwise — so the built-in compressed fonts get the same lift as the SD and
// vector paths. fiFontFree releases either region.

namespace {
// Page slots outlive their scope only above this free heap: the floor SdCardFont
// uses for its retained glyphs, clear of the reader's build and render gates.
constexpr size_t RETAIN_MIN_FREE_HEAP = 40 * 1024;
}  // namespace

FontDecompressor::~FontDecompressor() { deinit(); }

bool FontDecompressor::init() {
  clearCache();
  return true;
}

void FontDecompressor::deinit() {
  freePageBuffer();
  freeHotGroup();
}

void FontDecompressor::clearCache() {
  freePageBuffer();
  freeHotGroup();
}

void FontDecompressor::trimCache() {
  freeHotGroup();
  if (ESP.getFreeHeap() < RETAIN_MIN_FREE_HEAP) freePageBuffer();
  scopeSerial++;
}

void FontDecompressor::freePageBuffer() {
  for (uint8_t s = 0; s < pageSlotCount; s++) {
    fiFontFree(pageSlots[s].buffer);
    fiFontFree(pageSlots[s].glyphs);
    pageSlots[s] = {};
  }
  pageSlotCount = 0;
}

FontDecompressor::PageSlot* FontDecompressor::findSlot(const EpdFontData* fontData) {
  for (uint8_t s = 0; s < pageSlotCount; s++) {
    if (pageSlots[s].fontData == fontData) return &pageSlots[s];
  }
  return nullptr;
}

FontDecompressor::PageSlot* FontDecompressor::acquireSlot(const EpdFontData* fontData) {
  PageSlot* slot = nullptr;
  if (pageSlotCount < MAX_PAGE_SLOTS) {
    slot = &pageSlots[pageSlotCount++];
  } else {
    // Evict the least recently used font, never one this scope has prewarmed.
    for (auto& candidate : pageSlots) {
      if (candidate.lastScope != scopeSerial && (!slot || candidate.lastScope < slot->lastScope)) slot = &candidate;
    }
    if (!slot) return nullptr;
    freeSlot(*slot);
  }
  slot->fontData = fontData;
  return slot;
}

void FontDecompressor::freeSlot(PageSlot& slot) {
  fiFontFree(slot.buffer);
  fiFontFree(slot.glyphs);
  slot.buffer = nullptr;
  slot.glyphs = nullptr;
  slot.glyphCount = 0;
  slot.bufferBytes = 0;
}

void FontDecompressor::freeHotGroup() {
  fiFontFree(hotGroup);
  hotGroup = nullptr;
  hotGroupCapacity = 0;
  hotGroupFont = nullptr;
  hotGroupIndex = UINT16_MAX;
  fiFontFree(hotGlyphBuf);
  hotGlyphBuf = nullptr;
  hotGlyphBufCapacity = 0;
}

bool FontDecompressor::ensureCapacity(uint8_t*& buf, uint32_t& capacity, uint32_t needed) {
  if (capacity >= needed) return true;
  // Grow-only, free-then-malloc: every caller fully rewrites the buffer after a grow, so the
  // old contents are dead -- freeing first gives the allocator its best shot on a tight heap.
  fiFontFree(buf);
  buf = static_cast<uint8_t*>(fiFontMalloc(needed));  // owned by FontDecompressor, freed in freeHotGroup()
  capacity = buf ? needed : 0;
  return buf != nullptr;
}

uint16_t FontDecompressor::getGroupIndex(const EpdFontData* fontData, uint32_t glyphIndex) {
  // O(1) path for frequency-grouped fonts with glyphToGroup mapping
  if (fontData->glyphToGroup != nullptr) {
    return fontData->glyphToGroup[glyphIndex];
  }

  // Contiguous-group fonts: linear scan
  for (uint16_t i = 0; i < fontData->groupCount; i++) {
    uint32_t first = fontData->groups[i].firstGlyphIndex;
    if (glyphIndex >= first && glyphIndex < first + fontData->groups[i].glyphCount) {
      return i;
    }
  }
  return fontData->groupCount;  // sentinel = not found
}

bool FontDecompressor::decompressGroup(const EpdFontData* fontData, uint16_t groupIndex, uint8_t* outBuf,
                                       uint32_t outSize) {
  const EpdFontGroup& group = fontData->groups[groupIndex];

  const uint32_t tDecomp = millis();
  inflateReader.init(false);
  inflateReader.setSource(&fontData->bitmap[group.compressedOffset], group.compressedSize);
  if (!inflateReader.read(outBuf, outSize)) {
    stats.decompressTimeMs += millis() - tDecomp;
    LOG_ERR("FDC", "Decompression failed for group %u", groupIndex);
    return false;
  }
  stats.decompressTimeMs += millis() - tDecomp;
  return true;
}

// --- Byte-aligned helpers ---

uint32_t FontDecompressor::getAlignedOffset(const EpdFontData* fontData, uint16_t groupIndex, uint32_t glyphIndex) {
  uint32_t offset = 0;

  auto accumGlyph = [&](const EpdGlyph& g) {
    if (g.width > 0 && g.height > 0) {
      offset += ((g.width + 3) / 4) * g.height;
    }
  };

  if (fontData->glyphToGroup) {
    // Frequency-grouped: scan glyphs before glyphIndex that belong to this group
    for (uint32_t i = 0; i < glyphIndex; i++) {
      if (fontData->glyphToGroup[i] == groupIndex) {
        accumGlyph(fontData->glyph[i]);
      }
    }
  } else {
    // Contiguous-group: sum aligned sizes of preceding glyphs in the group
    const EpdFontGroup& group = fontData->groups[groupIndex];
    for (uint32_t i = group.firstGlyphIndex; i < glyphIndex; i++) {
      accumGlyph(fontData->glyph[i]);
    }
  }

  return offset;
}

void FontDecompressor::compactSingleGlyph(const uint8_t* alignedSrc, uint8_t* packedDst, uint8_t width,
                                          uint8_t height) {
  if (width == 0 || height == 0) return;
  const uint32_t rowStride = (width + 3) / 4;
  if (width % 4 == 0) {
    memcpy(packedDst, alignedSrc, rowStride * height);
    return;
  }
  uint8_t outByte = 0, outBits = 0;
  uint32_t writeIdx = 0;
  for (uint8_t y = 0; y < height; y++) {
    for (uint8_t x = 0; x < width; x++) {
      outByte = (outByte << 2) | ((alignedSrc[y * rowStride + x / 4] >> ((3 - (x % 4)) * 2)) & 0x3);
      outBits += 2;
      if (outBits == 8) {
        packedDst[writeIdx++] = outByte;
        outByte = 0;
        outBits = 0;
      }
    }
  }
  if (outBits > 0) packedDst[writeIdx] = outByte << (8 - outBits);
}

// --- getBitmap: page buffer → hot group → decompress ---

const uint8_t* FontDecompressor::getBitmap(const EpdFontData* fontData, const EpdGlyph* glyph, uint32_t glyphIndex) {
  const uint32_t tStart = micros();
  stats.getBitmapCalls++;

  if (!fontData->groups || fontData->groupCount == 0) {
    stats.getBitmapTimeUs += micros() - tStart;
    return &fontData->bitmap[glyph->dataOffset];
  }

  // Check page buffer slots (populated by prewarmCache — one slot per font style)
  for (uint8_t s = 0; s < pageSlotCount; s++) {
    const auto& slot = pageSlots[s];
    if (slot.fontData != fontData || slot.glyphCount == 0) continue;

    int left = 0, right = slot.glyphCount - 1;
    while (left <= right) {
      int mid = left + (right - left) / 2;
      if (slot.glyphs[mid].glyphIndex == glyphIndex) {
        if (slot.glyphs[mid].bufferOffset != UINT32_MAX) {
          stats.cacheHits++;
          stats.getBitmapTimeUs += micros() - tStart;
          return &slot.buffer[slot.glyphs[mid].bufferOffset];
        }
        break;  // Not extracted during prewarm; fall through to hot-group path
      }
      if (slot.glyphs[mid].glyphIndex < glyphIndex)
        left = mid + 1;
      else
        right = mid - 1;
    }
    break;  // Found the right slot but glyph wasn't in it; don't check other slots
  }

  // Fallback: hot group slot
  uint16_t groupIndex = getGroupIndex(fontData, glyphIndex);
  if (groupIndex >= fontData->groupCount) {
    LOG_ERR("FDC", "Glyph %u not found in any group", glyphIndex);
    stats.getBitmapTimeUs += micros() - tStart;
    return nullptr;
  }

  // Check if hot group already has this group decompressed — if not, decompress it
  if (!(hotGroup != nullptr && hotGroupFont == fontData && hotGroupIndex == groupIndex)) {
    stats.cacheMisses++;
    const EpdFontGroup& group = fontData->groups[groupIndex];

    // ensureCapacity may free the buffer, so the cached-group identity dies with it either way.
    hotGroupFont = nullptr;
    hotGroupIndex = UINT16_MAX;
    if (!ensureCapacity(hotGroup, hotGroupCapacity, group.uncompressedSize)) {
      LOG_ERR("FDC", "Failed to allocate %u bytes for hot group %u", group.uncompressedSize, groupIndex);
      stats.getBitmapTimeUs += micros() - tStart;
      return nullptr;
    }

    if (!decompressGroup(fontData, groupIndex, hotGroup, group.uncompressedSize)) {
      stats.getBitmapTimeUs += micros() - tStart;
      return nullptr;
    }

    hotGroupFont = fontData;
    hotGroupIndex = groupIndex;
    stats.hotGroupBytes = group.uncompressedSize;
  } else {
    stats.cacheHits++;
  }

  // Compact just the requested glyph from byte-aligned data into scratch buffer
  if (!ensureCapacity(hotGlyphBuf, hotGlyphBufCapacity, glyph->dataLength)) {
    LOG_ERR("FDC", "Failed to allocate %u bytes for glyph scratch", (unsigned)glyph->dataLength);
    stats.getBitmapTimeUs += micros() - tStart;
    return nullptr;
  }

  uint32_t alignedOff = getAlignedOffset(fontData, groupIndex, glyphIndex);
  compactSingleGlyph(&hotGroup[alignedOff], hotGlyphBuf, glyph->width, glyph->height);
  stats.getBitmapTimeUs += micros() - tStart;
  return hotGlyphBuf;
}

// --- Prewarm: pre-decompress glyph bitmaps for a page of text ---

int32_t FontDecompressor::findGlyphIndex(const EpdFontData* fontData, uint32_t codepoint) {
  const EpdUnicodeInterval* intervals = fontData->intervals;
  const int count = fontData->intervalCount;

  if (count == 0) return -1;

  // Binary search
  int left = 0;
  int right = count - 1;

  while (left <= right) {
    const int mid = left + (right - left) / 2;
    const EpdUnicodeInterval* interval = &intervals[mid];

    if (codepoint < interval->first) {
      right = mid - 1;
    } else if (codepoint > interval->last) {
      left = mid + 1;
    } else {
      return static_cast<int32_t>(interval->offset + (codepoint - interval->first));
    }
  }

  return -1;
}

int FontDecompressor::prewarmCache(const EpdFontData* fontData, const char* utf8Text) {
  if (!fontData || !fontData->groups || !utf8Text) return 0;

  // Step 1: Collect unique glyph indices needed for this page
  uint32_t neededGlyphs[MAX_PAGE_GLYPHS];
  uint16_t glyphCount = 0;
  bool glyphCapWarned = false;

  const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8Text);
  while (*p) {
    uint32_t cp = utf8NextCodepoint(&p);
    if (cp == 0) break;

    int32_t glyphIdx = findGlyphIndex(fontData, cp);
    if (glyphIdx < 0) continue;

    // Deduplicate
    bool found = false;
    for (uint16_t i = 0; i < glyphCount; i++) {
      if (neededGlyphs[i] == static_cast<uint32_t>(glyphIdx)) {
        found = true;
        break;
      }
    }
    if (!found) {
      if (glyphCount < MAX_PAGE_GLYPHS) {
        neededGlyphs[glyphCount++] = static_cast<uint32_t>(glyphIdx);
      } else if (!glyphCapWarned) {
        LOG_DBG("FDC", "Glyph cap (%u) reached during prewarm; excess glyphs will use hot-group fallback",
                MAX_PAGE_GLYPHS);
        glyphCapWarned = true;
      }
    }
  }

  // Add ligature output glyphs: if both input codepoints of a ligature pair are
  // in the needed set, the output glyph will be queried during rendering.
  if (fontData->ligaturePairs && fontData->ligaturePairCount > 0) {
    for (uint32_t li = 0; li < fontData->ligaturePairCount && glyphCount < MAX_PAGE_GLYPHS; li++) {
      uint32_t leftCp = fontData->ligaturePairs[li].pair >> 16;
      uint32_t rightCp = fontData->ligaturePairs[li].pair & 0xFFFF;

      int32_t leftIdx = findGlyphIndex(fontData, leftCp);
      int32_t rightIdx = findGlyphIndex(fontData, rightCp);
      if (leftIdx < 0 || rightIdx < 0) continue;

      // Check if both inputs are in neededGlyphs
      bool hasLeft = false, hasRight = false;
      for (uint16_t i = 0; i < glyphCount; i++) {
        if (neededGlyphs[i] == static_cast<uint32_t>(leftIdx)) hasLeft = true;
        if (neededGlyphs[i] == static_cast<uint32_t>(rightIdx)) hasRight = true;
        if (hasLeft && hasRight) break;
      }
      if (!hasLeft || !hasRight) continue;

      int32_t outIdx = findGlyphIndex(fontData, fontData->ligaturePairs[li].ligatureCp);
      if (outIdx < 0) continue;

      // Deduplicate
      bool found = false;
      for (uint16_t i = 0; i < glyphCount; i++) {
        if (neededGlyphs[i] == static_cast<uint32_t>(outIdx)) {
          found = true;
          break;
        }
      }
      if (!found) {
        neededGlyphs[glyphCount++] = static_cast<uint32_t>(outIdx);
      }
    }
  }

  if (glyphCount == 0) return 0;
  stats.prewarmGlyphs += glyphCount;
  std::sort(neededGlyphs, neededGlyphs + glyphCount);

  PageSlot* existing = findSlot(fontData);
  if (!existing) existing = acquireSlot(fontData);
  if (!existing) {
    LOG_ERR("FDC", "All %u page buffer slots in use, cannot prewarm fontData=%p", MAX_PAGE_SLOTS, (void*)fontData);
    return -1;
  }
  PageSlot& slot = *existing;
  slot.lastScope = scopeSerial;

  // Step 2: Count needed glyphs the slot already holds, and the size of the union
  uint16_t reused = 0;
  uint32_t unionCount = 0;
  {
    uint16_t i = 0;
    for (uint16_t j = 0; j < slot.glyphCount; j++) {
      if (slot.glyphs[j].bufferOffset == UINT32_MAX) continue;
      while (i < glyphCount && neededGlyphs[i] < slot.glyphs[j].glyphIndex) {
        i++;
        unionCount++;
      }
      if (i < glyphCount && neededGlyphs[i] == slot.glyphs[j].glyphIndex) {
        i++;
        reused++;
      }
      unionCount++;
    }
    unionCount += glyphCount - i;
  }
  if (reused == glyphCount) {
    stats.prewarmReused += reused;
    return 0;
  }

  // Step 3: Build the new sorted lookup table and buffer: the union while it fits
  // the page cap, else this text alone. Under heap pressure, or if they cannot be
  // allocated next to the old ones, free the old ones first.
  const auto dropResident = [&]() {
    freeSlot(slot);
    reused = 0;
    unionCount = glyphCount;
  };
  PageGlyphEntry* glyphs = nullptr;
  uint8_t* buffer = nullptr;
  uint16_t newCount = 0;
  uint32_t totalBytes = 0;
  const auto allocate = [&]() {
    const bool keepResident = unionCount <= MAX_PAGE_GLYPHS;
    newCount = static_cast<uint16_t>(keepResident ? unionCount : glyphCount);
    glyphs = static_cast<PageGlyphEntry*>(fiFontMalloc(newCount * sizeof(PageGlyphEntry)));
    if (!glyphs) return false;
    // bufferOffset = UINT32_MAX means not yet extracted
    uint16_t n = 0;
    uint16_t i = 0;
    for (uint16_t j = 0; keepResident && j < slot.glyphCount; j++) {
      const uint32_t resident = slot.glyphs[j].glyphIndex;
      if (slot.glyphs[j].bufferOffset == UINT32_MAX) continue;
      while (i < glyphCount && neededGlyphs[i] < resident) glyphs[n++] = {neededGlyphs[i++], UINT32_MAX, 0};
      if (i < glyphCount && neededGlyphs[i] == resident) i++;
      glyphs[n++] = {resident, UINT32_MAX, 0};
    }
    while (i < glyphCount) glyphs[n++] = {neededGlyphs[i++], UINT32_MAX, 0};
    totalBytes = 0;
    for (uint16_t k = 0; k < newCount; k++) totalBytes += fontData->glyph[glyphs[k].glyphIndex].dataLength;
    buffer = static_cast<uint8_t*>(fiFontMalloc(totalBytes > 0 ? totalBytes : 1));
    if (buffer) return true;
    fiFontFree(glyphs);
    glyphs = nullptr;
    return false;
  };
  if (ESP.getFreeHeap() < RETAIN_MIN_FREE_HEAP) dropResident();
  if (!allocate() && slot.glyphCount > 0) {
    dropResident();
    allocate();
  }
  if (!buffer) {
    LOG_ERR("FDC", "Failed to allocate page buffer (%u bytes, %u glyphs)", totalBytes, newCount);
    return glyphCount;
  }
  stats.pageBufferBytes += totalBytes;
  stats.pageGlyphsBytes += newCount * sizeof(PageGlyphEntry);
  stats.prewarmReused += reused;

  // Copy the glyphs the slot already holds (both tables are sorted)
  uint32_t writeOffset = 0;
  for (uint16_t k = 0, j = 0; k < newCount; k++) {
    const uint32_t glyphIndex = glyphs[k].glyphIndex;
    while (j < slot.glyphCount && slot.glyphs[j].glyphIndex < glyphIndex) j++;
    if (j == slot.glyphCount || slot.glyphs[j].glyphIndex != glyphIndex || slot.glyphs[j].bufferOffset == UINT32_MAX) {
      continue;
    }
    const uint16_t length = fontData->glyph[glyphIndex].dataLength;
    memcpy(&buffer[writeOffset], &slot.buffer[slot.glyphs[j].bufferOffset], length);
    glyphs[k].bufferOffset = writeOffset;
    writeOffset += length;
  }
  freeSlot(slot);
  slot.buffer = buffer;
  slot.glyphs = glyphs;
  slot.glyphCount = newCount;
  slot.bufferBytes = totalBytes;

  // Collect the groups of the glyphs still missing
  uint16_t neededGroups[128];
  uint8_t groupCount = 0;
  bool groupCapWarned = false;

  for (uint16_t i = 0; i < slot.glyphCount; i++) {
    if (slot.glyphs[i].bufferOffset != UINT32_MAX) continue;
    uint16_t gi = getGroupIndex(fontData, slot.glyphs[i].glyphIndex);
    bool found = false;
    for (uint8_t j = 0; j < groupCount; j++) {
      if (neededGroups[j] == gi) {
        found = true;
        break;
      }
    }
    if (!found) {
      if (groupCount < 128) {
        neededGroups[groupCount++] = gi;
      } else if (!groupCapWarned) {
        LOG_DBG("FDC", "Group cap (128) reached during prewarm; some groups will use hot-group fallback");
        groupCapWarned = true;
      }
    }
  }

  stats.uniqueGroupsAccessed += groupCount;

  // Step 3b: Pre-scan to compute each needed glyph's byte-aligned offset within its group.
  // This avoids recomputing aligned offsets per group during extraction in step 4.
  uint32_t groupAlignedTracker[128] = {};  // running byte-aligned offset for each needed group

  if (fontData->glyphToGroup) {
    // Frequency-grouped: single O(totalGlyphs) pass through glyphToGroup
    const auto& lastInterval = fontData->intervals[fontData->intervalCount - 1];
    const uint32_t totalGlyphs = lastInterval.offset + (lastInterval.last - lastInterval.first + 1);

    for (uint32_t i = 0; i < totalGlyphs; i++) {
      const uint16_t gi = fontData->glyphToGroup[i];
      // Find this glyph's group position in neededGroups
      uint8_t gpPos = groupCount;
      for (uint8_t j = 0; j < groupCount; j++) {
        if (neededGroups[j] == gi) {
          gpPos = j;
          break;
        }
      }
      if (gpPos == groupCount) continue;  // not a needed group

      const EpdGlyph& glyph = fontData->glyph[i];

      // Binary search in sorted slot.glyphs to find if glyph i is needed
      int left = 0, right = (int)slot.glyphCount - 1;
      while (left <= right) {
        const int mid = left + (right - left) / 2;
        if (slot.glyphs[mid].glyphIndex == i) {
          slot.glyphs[mid].alignedOffset = groupAlignedTracker[gpPos];
          break;
        }
        if (slot.glyphs[mid].glyphIndex < i)
          left = mid + 1;
        else
          right = mid - 1;
      }

      if (glyph.width > 0 && glyph.height > 0) {
        groupAlignedTracker[gpPos] += ((glyph.width + 3) / 4) * glyph.height;
      }
    }
  } else {
    // Contiguous-group: iterate each needed group's glyphs directly
    for (uint8_t g = 0; g < groupCount; g++) {
      const EpdFontGroup& group = fontData->groups[neededGroups[g]];
      uint32_t alignedOff = 0;
      for (uint16_t j = 0; j < group.glyphCount; j++) {
        const uint32_t glyphI = group.firstGlyphIndex + j;
        const EpdGlyph& glyph = fontData->glyph[glyphI];

        int left = 0, right = (int)slot.glyphCount - 1;
        while (left <= right) {
          const int mid = left + (right - left) / 2;
          if (slot.glyphs[mid].glyphIndex == glyphI) {
            slot.glyphs[mid].alignedOffset = alignedOff;
            break;
          }
          if (slot.glyphs[mid].glyphIndex < glyphI)
            left = mid + 1;
          else
            right = mid - 1;
        }

        if (glyph.width > 0 && glyph.height > 0) {
          alignedOff += ((glyph.width + 3) / 4) * glyph.height;
        }
      }
    }
  }

  // Step 4: For each unique group, decompress to temp buffer and extract needed glyphs
  int missed = 0;

  for (uint8_t g = 0; g < groupCount; g++) {
    uint16_t groupIdx = neededGroups[g];
    const EpdFontGroup& group = fontData->groups[groupIdx];

    auto* tempBuf = static_cast<uint8_t*>(fiFontMalloc(group.uncompressedSize));
    if (!tempBuf) {
      LOG_ERR("FDC", "Failed to allocate temp buffer (%u bytes) for group %u", group.uncompressedSize, groupIdx);
      missed++;
      continue;
    }
    if (group.uncompressedSize > stats.peakTempBytes) {
      stats.peakTempBytes = group.uncompressedSize;
    }

    if (!decompressGroup(fontData, groupIdx, tempBuf, group.uncompressedSize)) {
      fiFontFree(tempBuf);
      missed++;
      continue;
    }

    // Extract needed glyphs directly from the byte-aligned temp buffer, compacting on the fly.
    // alignedOffset was pre-computed in step 3b — no full-group compact scan needed.
    for (uint16_t i = 0; i < slot.glyphCount; i++) {
      if (slot.glyphs[i].bufferOffset != UINT32_MAX) continue;  // already extracted
      if (getGroupIndex(fontData, slot.glyphs[i].glyphIndex) != groupIdx) continue;

      const EpdGlyph& glyph = fontData->glyph[slot.glyphs[i].glyphIndex];
      compactSingleGlyph(&tempBuf[slot.glyphs[i].alignedOffset], &slot.buffer[writeOffset], glyph.width, glyph.height);
      slot.glyphs[i].bufferOffset = writeOffset;
      writeOffset += glyph.dataLength;
      stats.prewarmDecoded++;
    }

    fiFontFree(tempBuf);
  }

  LOG_DBG("FDC", "Prewarm: %u glyphs (%u reused) in %u bytes from %u groups (%d missed)", glyphCount, reused,
          writeOffset, groupCount, missed);

  return missed;
}

// --- Stats ---

void FontDecompressor::resetStats() { stats = Stats{}; }

void FontDecompressor::logStats(const char* label) {
  if (stats.prewarmGlyphs > 0 || stats.getBitmapCalls > 0) {
    LOG_DBG("FDC", "[%s] prewarm: glyphs=%u reused=%u decoded=%u groups=%u inflate=%ums | draw: hits=%u misses=%u",
            label, static_cast<unsigned>(stats.prewarmGlyphs), static_cast<unsigned>(stats.prewarmReused),
            static_cast<unsigned>(stats.prewarmDecoded), static_cast<unsigned>(stats.uniqueGroupsAccessed),
            static_cast<unsigned>(stats.decompressTimeMs), static_cast<unsigned>(stats.cacheHits),
            static_cast<unsigned>(stats.cacheMisses));
    uint32_t residentBytes = 0;
    for (uint8_t s = 0; s < pageSlotCount; s++) residentBytes += pageSlots[s].bufferBytes;
    LOG_DBG("FDC", "[%s] mem: resident=%u slots=%u pageBuf=%u pageGlyphs=%u hotGroup=%u peakTemp=%u getBitmap=%uus/%u",
            label, static_cast<unsigned>(residentBytes), static_cast<unsigned>(pageSlotCount),
            static_cast<unsigned>(stats.pageBufferBytes), static_cast<unsigned>(stats.pageGlyphsBytes),
            static_cast<unsigned>(stats.hotGroupBytes), static_cast<unsigned>(stats.peakTempBytes),
            static_cast<unsigned>(stats.getBitmapTimeUs), static_cast<unsigned>(stats.getBitmapCalls));
  }
  resetStats();
}
