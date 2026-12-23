#pragma once
namespace CpuReadabilityCacheTests
{
using namespace IntegratedController;
static void Check()
{
    const uintptr_t p = 0x10000, page = 0x1000;
    // Adjacent pages become one range in any order, and lookups skip to its end.
    CpuReadabilityCache cache;
    cache.Insert(p, p + page);
    cache.Insert(p + 2 * page, p + 3 * page);
    assert(cache.count == 2);
    cache.Insert(p + page, p + 2 * page);
    assert(cache.count == 1 && cache.Find(p) == p + 3 * page && cache.Find(p - 1) == 0);
    assert(cache.Find(p + 2 * page + 5) == p + 3 * page);
    assert(cache.Find(p + 3 * page) == 0 && cache.Find(p - 1) == 0);
    // Overlap and containment keep the union; nothing shrinks.
    cache.Insert(p + page, p + 5 * page);
    assert(cache.count == 1 && cache.Find(p) == p + 5 * page);
    cache.Insert(p + page, p + 2 * page);
    assert(cache.count == 1 && cache.Find(p) == p + 5 * page);
    cache.Insert(p + 9 * page, p + 9 * page);
    assert(cache.count == 1);

    // Ranges with gaps stay separate, move to the tree past 16, and still merge there.
    CpuReadabilityCache many;
    for (uintptr_t i = 0; i < 40; ++i) many.Insert(p + i * 2 * page, p + i * 2 * page + page);
    assert(many.tree.size() == 40);
    assert(many.Find(p + page) == 0);
    for (uintptr_t i = 0; i < 39; ++i) many.Insert(p + i * 2 * page + page, p + i * 2 * page + 2 * page);
    assert(many.tree.size() == 1 && many.tree.begin()->first == p && many.tree.begin()->second == p + 79 * page);
    assert(many.Find(p + 50 * page) == p + 79 * page && many.Find(p + 79 * page) == 0);

    // A cold page's region certificate covers the pages around it that were certified alone.
    CpuReadabilityCache region;
    region.Insert(p + 3 * page, p + 4 * page);
    region.Insert(p + 7 * page, p + 8 * page);
    region.Insert(p, p + 64 * page);
    assert(region.count == 1 && region.Find(p + 7 * page) == p + 64 * page);

    // 300 single pages, as a capture certifies them while driving, stay one inline range.
    CpuReadabilityCache pages;
    for (uintptr_t i = 0; i < 300; ++i) pages.Insert(p + i * page, p + (i + 1) * page);
    assert(pages.tree.empty() && pages.count == 1 && pages.Find(p) == p + 300 * page);
    puts("PASS: readability ranges merge when they touch or overlap, inline and in the tree, and gaps stay uncertified");
}
}
