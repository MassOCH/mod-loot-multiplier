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

    // Parses configuration only. Item ids are NOT checked against the item store here:
    // OnAfterConfigLoad runs while the world is still starting up, several seconds before
    // ObjectMgr loads item templates, so every lookup at this point returns nullptr and
    // every configured id would be discarded as "does not exist".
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

            _items.insert(*itemId);
        }
    }

    // Drops configured ids that no ItemTemplate backs. A configured id that does not exist
    // is worth saying out loud rather than silently doing nothing, since the symptom is
    // "my setting had no effect". Only call once item templates are loaded.
    void ValidateItems()
    {
        for (std::unordered_set<uint32>::iterator itr = _items.begin(); itr != _items.end();)
        {
            if (sObjectMgr->GetItemTemplate(*itr))
            {
                ++itr;
                continue;
            }

            LOG_WARN("module", "mod-loot-multiplier: item {} in LootMultiplier.Items does not exist, skipped.", *itr);
            itr = _items.erase(itr);
        }
    }

    void ReportState()
    {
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
    // The hook list must stay explicit and minimal. Passing no list at all makes the
    // base constructor enable EVERY hook of this script type, which is not what this
    // module wants and, for MiscScript, is actively harmful (see below).
    LootMultiplierWorldScript() : WorldScript("LootMultiplierWorldScript", {
        WORLDHOOK_ON_AFTER_CONFIG_LOAD,
        WORLDHOOK_ON_STARTUP
    }) { }

    void OnAfterConfigLoad(bool reload) override
    {
        LoadConfig();

        // A cold boot has no item templates yet, so validation waits for OnStartup.
        // A runtime `.reload config` happens with the world already up, and is the only
        // path that can validate immediately.
        if (reload)
        {
            ValidateItems();
            ReportState();
        }
    }

    void OnStartup() override
    {
        ValidateItems();
        ReportState();
    }
};

class LootMultiplierMiscScript : public MiscScript
{
public:
    // Do not drop this hook list. MiscScript's constructor treats an empty list as
    // "enable all hooks", which would register this script for MISCHOOK_ON_DESTRUCT_GROUP
    // among others. Group destructors run during process teardown, after ScriptMgr::Unload
    // has deleted every script object, and the dispatcher does not clear its hook index on
    // unload - so the shutdown path dispatches through a freed object and segfaults.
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
