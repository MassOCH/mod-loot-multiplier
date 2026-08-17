# mod-loot-multiplier

Multiplies the dropped quantity of specific items at runtime, after the loot template
has been rolled.

## Why a module and not a SQL edit

The obvious way to make a boss drop more emblems is to raise `MinCount`/`MaxCount` in
`creature_loot_template`. That works until an upstream world database update touches
that boss: loot fixes are normally shipped as `DELETE FROM creature_loot_template WHERE
Entry = X` followed by a fresh `INSERT`, which takes any local edit with it.

Custom SQL under `data/sql/custom/db_world/` is applied *after* upstream updates within a
single updater run, but it is tracked by name and hash and applied only once — so it does
not re-run when a later upstream update overwrites the same rows. The revert is silent.

This module never touches the loot tables. It adjusts counts in memory each time loot is
generated, so there is nothing for a database update to overwrite.

## How it works

Hooks `MiscScript::OnAfterLootTemplateProcess`, which fires immediately after the loot
template is processed and before group loot access rights are assigned. Any item in the
configured list has its stack count multiplied.

### Clamping

The result is clamped to the item's own maximum stack size, and to **255**.

The second clamp is load-bearing rather than defensive: the core stores a loot stack in
`LootItem::count`, declared `uint8 count : 8`. An unclamped larger value wraps and yields
a *smaller* drop than before the multiplication.

### Scope

Creature loot only (`LootTemplates_Creature`). The hook also fires for gameobject,
fishing, disenchant, mail and container loot; those are excluded deliberately. Disenchant
in particular would otherwise become a dust duplicator.

Widening the scope is a one-line change if a use case appears.

## Configuration

See `conf/mod_loot_multiplier.conf.dist`. Config is re-read on `.reload config`, so the
multiplier and item list can be tuned on a live server without a restart.

```
LootMultiplier.Enable     = 1
LootMultiplier.Multiplier = 2
LootMultiplier.Items      = "49426,47241,29434"
```

Unparsable entries and item IDs that do not exist are skipped with a warning at startup
rather than failing silently, since the symptom of a typo is otherwise just "my setting
did nothing".

## Choosing items

Every currency that actually drops from a boss on 3.3.5a:

| ID | Item | Boss entries | Covers |
|----|------|--------------|--------|
| 47241 | Emblem of Triumph | 145 | Naxxramas, Ulduar, Trial of the Crusader |
| 29434 | Badge of Justice | 107 | Burning Crusade raids and heroics |
| 43228 | Stone Keeper's Shard | 107 | Wrath 5-man dungeons — **not** raids |
| 49426 | Emblem of Frost | 46 | Icecrown Citadel |
| 43016 | Dalaran Cooking Award | 5 | cooking dailies |
| 44990 | Champion's Seal | 1 | Argent Tournament |

Patch 3.3 consolidated the older Wrath raid emblems — Heroism, Valor and Conquest —
into Emblem of Triumph. Those IDs still exist as items but have no loot table entries,
so adding them does nothing on a stock database.

**Classic raids have no currency.** The badge system began in the Burning Crusade.
Molten Core through Naxxramas-40 awarded direct drop loot, reputation and tier tokens;
Zul'Gurub coins and Ahn'Qiraj scarabs are quest turn-ins rather than currency, so there
is nothing to multiply for that era.

Prefer genuine currency: item `class = 10` with `BagFamily = 8192`. Trade goods are
tempting to add — Frozen Orb is the obvious candidate — but they are tradeable, so
multiplying them inflates the crafting economy rather than the rate at which players
earn gear. That may be what you want, but it is a different decision from "more raid
currency" and worth making deliberately.
