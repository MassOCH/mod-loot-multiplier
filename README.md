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
LootMultiplier.Items      = "49426,47241,45624,40753,40752,43102"
```

Unparsable entries and item IDs that do not exist are skipped with a warning at startup
rather than failing silently, since the symptom of a typo is otherwise just "my setting
did nothing".

## Note on Wrath emblems

On a stock 3.3.5a database only Emblem of Frost (49426), Emblem of Triumph (47241) and
Frozen Orb (43102) actually drop. Patch 3.3 consolidated all pre-Icecrown raid emblems
into Emblem of Triumph, so Conquest, Valor and Heroism have no loot table entries at all.
They are included in the default list so the setting still behaves if that content is
restored; until then they are harmless no-ops.
