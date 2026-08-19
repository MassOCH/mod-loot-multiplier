/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license: https://github.com/azerothcore/azerothcore-wotlk/blob/master/LICENSE-AGPL3
 */

#include "Config.h"
#include "Log.h"
#include "LootMgr.h"
#include "ObjectMgr.h"
#include "ScriptMgr.h"
#include "StringConvert.h"
#include "Tokenize.h"

#include <unordered_set>

namespace
{
    // LootItem::count is a `uint8 count : 8` bitfield, so anything above 255
    // wraps silently. Every multiplication below is clamped against this.
    constexpr uint32 LOOT_COUNT_MAX = 255;

    bool _enabled = false;
    uint32 _multiplier = 1;
    std::unordered_set<uint32> _items;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("LootMultiplier.Enable", false);
        _multiplier = sConfigMgr->GetOption<uint32>("LootMultiplier.Multiplier", 1);

        _items.clear();

        std::string const raw = sConfigMgr->GetOption<std::string>("LootMultiplier.Items", "");
        for (std::string_view token : Acore::Tokenize(raw, ',', false))
        {
            Optional<uint32> const itemId = Acore::StringTo<uint32>(token);
            if (!itemId || !*itemId)
            {
                LOG_WARN("module", "mod-loot-multiplier: ignoring unparsable entry '{}' in LootMultiplier.Items.", token);
                continue;
            }

            // A configured id that no longer exists is worth saying out loud rather
            // than silently doing nothing, since the symptom is "my setting had no effect".
            if (!sObjectMgr->GetItemTemplate(*itemId))
            {
                LOG_WARN("module", "mod-loot-multiplier: item {} in LootMultiplier.Items does not exist, skipped.", *itemId);
                continue;
            }

            _items.insert(*itemId);
        }

        if (_enabled && (_multiplier <= 1 || _items.empty()))
        {
            LOG_WARN("module", "mod-loot-multiplier: enabled but inert (multiplier={}, items={}).", _multiplier, _items.size());
            return;
        }

        LOG_INFO("module", "mod-loot-multiplier: enabled={}, multiplier={}, items={}.", _enabled, _multiplier, _items.size());
    }
}

class LootMultiplierWorldScript : public WorldScript
{
public:
    LootMultiplierWorldScript() : WorldScript("LootMultiplierWorldScript", {
        WORLDHOOK_ON_AFTER_CONFIG_LOAD
    }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        LoadConfig();
    }
};

class LootMultiplierMiscScript : public MiscScript
{
public:
    LootMultiplierMiscScript() : MiscScript("LootMultiplierMiscScript", {
        MISCHOOK_ON_AFTER_LOOT_TEMPLATE_PROCESS
    }) { }

    void OnAfterLootTemplateProcess(Loot* loot, LootTemplate const* /*tab*/, LootStore const& store,
                                    Player* /*lootOwner*/, bool /*personal*/, bool /*noEmptyError*/,
                                    uint16 /*lootMode*/) override
    {
        if (!_enabled || _multiplier <= 1 || _items.empty() || !loot)
            return;

        // Creature loot only. This hook also fires for gameobject, fishing, disenchant,
        // mail and container loot; multiplying a currency that arrives through one of
        // those is not what "more currency per boss" means, and disenchant in particular
        // would turn into a dust duplicator.
        if (&store != &LootTemplates_Creature)
            return;

        for (LootItem& item : loot->items)
        {
            if (!item.count || !_items.contains(item.itemid))
                continue;

            uint32 limit = LOOT_COUNT_MAX;
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item.itemid))
                limit = std::min<uint32>(limit, proto->GetMaxStackSize());

            uint32 const scaled = std::min<uint32>(uint32(item.count) * _multiplier, limit);
            item.count = uint8(scaled);
        }
    }
};

void AddSC_loot_multiplier()
{
    new LootMultiplierWorldScript();
    new LootMultiplierMiscScript();
}
