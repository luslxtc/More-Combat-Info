# More Combat Info: How Damage Prediction Works (Player Guide)

Target build: Fallout 76 Steam 1.7.28.11 (More Combat Info 1.4.3)

More Combat Info (MCI) is a read-only HUD overlay that estimates how much direct-hit damage your equipped ranged weapon will deal to the enemy and body part you currently have locked in VATS. It reads your live weapon mods, Perks, Legendary Mods, distance, and the target's resistances without modifying game memory or intercepting server combat packets.

---

## 1. What MCI Predicts (and Why It Says ESTIMATE)

### The Standard Prediction Scenario

Every number on the MCI HUD answers one specific question:

> *"If I fire a standard ranged shot right now at my current VATS target and selected body part -- without a VATS Critical, without a Sneak Attack, and excluding explosions or damage over time -- how much direct-hit damage does the client combat formula predict?"*

### Why Predicted Damage Is Always Marked `ESTIMATE` (or `~`)

On the HUD, `ESTIMATE` and the tilde marker (`~`) do not mean MCI is guessing random numbers. They mean the calculation is a **pre-shot projection** rather than an observed server health deduction:

- **Pre-shot weapon state**: MCI reads your currently equipped weapon instance in inventory before a projectile actually collides with a target.
- **Selected VATS part**: MCI calculates damage for the body part currently highlighted in VATS. For multi-projectile weapons (such as shotguns or a `Beam Splitter`), `Predicted Damage per Shot` assumes all projectiles strike that same selected part.
- **Unmodeled immunities**: Certain scripted invulnerability states or special damage absorptions are not fully modeled on the client preview path.

### The "Never Guess" Rule (`-- [CODE]`)

Many external damage calculators silently assume `0` or `1.0` when they encounter an unfamiliar Perk condition or enemy buff. MCI refuses to do that. If any required condition, target resistance, or weapon property cannot be verified with certainty, MCI hides the unreliable total and prints `-- [CODE]` (for example, `-- [RES01]` or `-- [EP36]`) while keeping every other valid row on screen.

---

## 2. Why MCI Differs from Your Pip-Boy and Weapon Inspect Card

Players often notice that neither `Base Damage B` nor `Predicted Damage per Shot` matches the damage number printed in the Pip-Boy or the Weapon Inspect screen. They answer two completely different questions:

1. **No target exists on the Pip-Boy card**: The Pip-Boy has no locked enemy, so it cannot include weak-point multipliers (`W`), target resistances, armor penetration (`Tank Killer`, `Anti-armor`), target debuffs (`Tenderizer`), crippled-target bonuses (`Easy Target`, `Tormentor`, `Shotgun Champ`), status-ailment bonuses (`Wound Salter`, `Deal Sealer`), or range falloff (`R`).
2. **Different internal order of operations**: The Pip-Boy item card folds certain weapon bonuses (such as `Number Cruncher` and elemental damage rows) through a UI-only display formula that differs from the live combat hit pipeline, and displays critical damage bonuses on a separate card line.
3. **Multi-projectile display formatting**: When a weapon fires multiple projectiles, the Pip-Boy simply divides its pre-target card row by the projectile count and prints `damage x N`. In actual combat, your full-shot damage passes through the enemy's nonlinear armor **before** being split across projectiles.

---

## 3. Choosing a HUD Mode (`Simple` / `Detailed` / `Diagnostic`)

You can switch modes at any time by editing `Mode=` under `[Display]` in `MoreCombatInfo.ini` (MCI hot-reloads the file within one second). Each mode builds on the previous one:

| Mode | Screen Footprint | What It Shows | When to Use It |
| :--- | :--- | :--- | :--- |
| `Simple` | Compact (9 groups) | VATS distance, `Range retention R`, `B`, `A`, `M`, `W`, `Armor retention`, `EP36`, `Damage / projectile`, and `Damage / shot`. | Everyday gameplay, boss fights, and quick build or weapon swaps. |
| `Detailed` | Medium (20 groups) | Everything in `Simple`, plus `W0`, per-type `q`, `Resistance` before and `After penetration`, `Pre-armor`, `Post-armor`, `Pre-range`, and active error descriptions. | Build crafting, testing armor penetration vs. raw damage, or checking which stage of the pipeline is bottlenecking your damage. |
| `Diagnostic` | Multi-page (35 groups) | Everything in `Detailed`, plus individual additive/multiplicative sub-terms, `Projectile Count (N)`, FormIDs, memory read budgets, snapshot consistency guards, and full error traces. | Troubleshooting `-- [CODE]` blockers, auditing exact Perk contributions, or recording `.jsonl` diagnostic logs. |

---

## 4. Overview: The 6-Stage Damage Pipeline

A direct ranged hit passes through six strict stages. Crucially, **multiple Physical damage sources merge together before hitting Physical armor once, whereas Energy, Fire, Cryo, and Poison channels each run through their own resistance in parallel** -- and **range falloff (`R`) and projectile splitting (`N`) happen at the very end, after armor**.

```mermaid
flowchart TD
    subgraph Stage1to3 ["Stages 1-3: Weapon & Weak Point (Per Damage Type)"]
        B_P1["Default Physical B"] --> D_P1["Pre-Armor Physical 1: B * (A + q) * M * W"]
        B_P2["Extra Physical B"] --> D_P2["Pre-Armor Physical 2: B * (A + q) * M * W"]
        B_E["Energy B"] --> D_E["Pre-Armor Energy: B * (A + q_Energy) * M * W"]
        B_F["Fire / Cryo / Poison B"] --> D_F["Pre-Armor Elemental: B * (A + q_Elem) * M * W"]
    end

    subgraph Stage4 ["Stage 4: Parallel Armor Mitigation"]
        D_P1 --> P_MERGE["Merge Physical Channels into One Physical Sum"]
        D_P2 --> P_MERGE
        P_MERGE --> ARM_P["Physical Resistance & Penetration -> Physical Armor Retention"]
        D_E --> ARM_E["Energy Resistance & Penetration -> Energy Armor Retention"]
        D_F --> ARM_F["Elemental Resistance & Penetration -> Elemental Armor Retention"]
    end

    subgraph Stage5 ["Stage 5: Target Incoming Multipliers"]
        ARM_P --> POST_P["Post-Armor Physical * Target Incoming Multipliers"]
        ARM_E --> POST_E["Post-Armor Energy * Target Incoming Multipliers"]
        ARM_F --> POST_F["Post-Armor Elemental * Target Incoming Multipliers"]
        POST_P --> SUM["Sum Health-Contributing Channels = Pre-Range-Falloff Damage"]
        POST_E --> SUM
        POST_F --> SUM
    end

    subgraph Stage6 ["Stage 6: Distance Falloff & Projectile Split"]
        SUM --> SHOT["Multiply by Range Retention R = Predicted Damage per Shot"]
        SHOT --> PROJ["Divide by Projectile Count N = Predicted Damage per Projectile"]
    end
```

---

## 5. Stage-by-Stage Breakdown

### Stage 1: Base Damage (`B`)

- **HUD Labels**: `B [default]`, `B [Physical]`, `B [Energy]`, or `B [<TypeID>]` (full group: `Base Damage B`).
- **What it is**: The post-mod base damage of your equipped weapon for each active damage type, scaled to the weapon's level. It is **not** unmodded crafting-bench damage; receiver, capacitor, barrel, and muzzle base-damage modifiers are already baked into `B`.
- **Separate damage buckets**: Many weapons have `B [default]: 0.00` alongside a populated typed row like `B [Energy]: 151.00`, or carry two active rows at once (such as Ballistic + Energy on a Plasma weapon, or Energy + Fire when a `Severe Beta Wave Tuner` or `Refined Beta Wave Tuner` is installed). Zero-damage default buckets are harmless and ignored by armor.
- **Step-wise integer rounding on mods**: When multiple weapon mods adjust a typed base damage bucket by percentages, Fallout 76 applies each mod step-by-step against the unmodded level-curve reference and truncates toward zero after each step.
  - *Example*: A Level 50 `Ultracite Laser` starts with an Energy curve reference of `87`. Installing an `Aligned Sniper Barrel` (`+35%`) and a `Beam Splitter` (`+40%`) does not produce `87 * 1.75 = 152.25`. Instead, the engine computes `trunc(87 + 87 * 0.35) = 117`, then `trunc(117 + 87 * 0.40) = 151`.
- **Multi-projectile mods do not pre-divide `B`**: Even though `Beam Splitter` increases projectile count from `1` to `5`, `B [Energy]` remains the whole-weapon base (`151.00`), not `151 / 5`.

---

### Stage 2: Additive Pool (`A` and `q`) vs. Multiplicative Factor (`M`)

Understanding why some Perks suffer from "diminishing returns" while others scale your entire build comes down to `A`, `q`, and `M`.

#### Common Additive Damage Factor (`A`)

- **HUD Label**: `A` (full group: `Additive Damage Factor A`).
- **How it works**: `A` starts at a baseline of `1.000`. Almost all standard conditional damage bonuses add percentage points directly into this single pool (`1.000 + bonus_1 + bonus_2 + ...`):
  - **Receiver firing multipliers**: Non-base firing damage bonuses from receivers.
  - **AP-cost scaling (`Number Cruncher`)**: Adds `+2%` (`+0.020`) per point of your weapon's **modded instance AP cost** (not your remaining AP bar). Changing mods that raise AP cost -- such as swapping `Solid State Series III` for `Spark-Gap Series III` on a `Tesla Cannon` -- directly raises `A`.
  - **Close / Distant bonuses (`Guerrilla`, `Guerrilla Master`, `Down Ranger`)**: Added when the raw 3D coordinate distance between you and the target crosses the game's close or far threshold.
    > **Distance Tip**: Do not judge `Guerrilla` or `Guerrilla Master` close-range thresholds directly from the HUD's `VATS Effective Distance` against giant bosses! `VATS Effective Distance` subtracts player and target bounding scales, whereas the close-damage bonus checks raw center-to-center 3D coordinates. Against a massive boss like `Ultracite Terror`, the HUD can read `28`--`36 Range units` while your raw coordinate distance is still well outside close-damage range (and may actually be triggering `Down Ranger` instead).
  - **Target debuff stacks (`Tenderizer`)**: Reads the live incoming-damage debuff accumulated on the target, including stacks applied by teammates.
  - **Target status & crippled limbs (`Easy Target`, `Tormentor`, `Wound Salter`, `Deal Sealer`, `Shotgun Champ`)**: Evaluated live from the locked target's crippled limbs and active status effects.
  - **Torso & appendage targeting (`Center Masochist` and limb-strike bonuses)**: Applied when your currently selected VATS body part matches the required region (for example, aiming at the Torso with `Center Masochist` adds `+0.250 / +0.500 / +0.750` to `A`).
  - **Consecutive hits & Onslaught / `Furious` stacks**: Reads your active consecutive-hit counter and active stack bonuses.
  - **Standard weapon Perks & 1-star Legendary Mods**: Conditional bonuses such as `Bloodied`, `Aristocrat's`, `Adrenaline`, and `Bullet Storm`. (Note: the random magazine-end `Last Shot` 2-star effect is treated as inactive by default so your baseline prediction does not spike or block.)

#### Damage-Type Additive Bonus (`q`)

- **HUD Label**: `q` in `Detailed` mode (full group: `Damage-Type Additive Bonus q`).
- **How it works**: Perks that boost one specific element -- such as `Science!` (Energy), `Pyro-Technician` (Fire), or `Cryologist` (Cryo) -- sit in `q` for that damage type only. In the pre-armor formula, `q` is **added to `A`** (`A + q`) for its matching bucket rather than multiplying `A`.

#### Multiplicative Damage Factor (`M`)

- **HUD Label**: `M` (full group: `Multiplicative Damage Factor M`).
- **How it works**: `M` starts at `1.000` and multiplies all true independent outgoing multipliers together (such as dedicated weapon-attack multipliers, global outgoing attack multipliers, and level-scaling rules). Because `M` multiplies the entire `(A + q)` sum, `+15%` in `M` (`1.150`) always yields a true `15%` damage increase regardless of how large `A` already is.

---

### Stage 3: Body Part & Weak Point Multiplier (`W0` -> `W`)

- **HUD Labels**: `W0` (`Base Body Part Multiplier W0`, `Detailed` mode) and `W` (`Body Part Damage Multiplier W`, `Simple` mode).
- **How it works**:
  1. Every enemy body part has a raw multiplier `W0` (for example, `1.000` on most torsos, `1.500` or `2.000` on heads, combat inhibitors, or blowholes).
  2. **Attacker weak-point bonuses** (such as `Faulty Spots` or `Gunslinger`) only apply if the selected part is a true weak point (`W0 > 1.000`). Aiming at a `1.000` torso skips weak-point multipliers.
  3. **Target body-part modifiers** apply next. For example, while `EN06 Guardian`'s shield is still up, its body-part protection zeroes out weak-point limb multipliers until the shield breaks.

After Stage 3, each damage bucket reaches its **Pre-Armor Damage**:

```text
Pre-Armor Damage (per bucket) = B * (A + q) * M * W
```

---

### Stage 4: Target Resistance, Penetration, and Armor Retention

- **HUD Labels**:
  - `Simple`: `Armor retention` (`Armor Damage Retention`)
  - `Detailed`: `Pre-armor`, `Resistance` (`Resistance Before Penetration`), `After penetration` (`Resistance After Penetration`), and `Post-armor` (`Post-Armor Damage`).

#### Step 4A: Effective Target Resistance & Armor Penetration

1. **Effective Resistance**: MCI reconstructs the enemy's live resistance for each active damage type from its creature template, **normalized combat level**, equipped armor pieces, and active buffs/debuffs.
   - *Why bosses get tankier through level scaling*: In modern Fallout 76 balance, many bosses gain durability by raising their normalized level rather than applying hidden percentage shields. For example, during `Event: Neurological Warfare`, each defeated `Storm Goliath` boosts the surviving robots' normalized level (`+15`, `+30`, `+45`), driving up their effective resistances. Major event bosses from older updates (such as `Ogua` ambushes or `Heart of the Swamp` bosses) use a similar `+25` normalized-level boost, which MCI reads automatically.
2. **Armor Penetration**: Your active penetration sources (`Tank Killer`, `Anti-armor`, weapon mods) reduce that effective resistance before the armor curve runs. Multi-rank Perks like `Tank Killer` use mutually exclusive rank conditions (Rank 2's `40%` penetration multiplies resistance by `0.60`, rather than stacking with Rank 1).

#### Step 4B: Nonlinear Armor Retention (Why Hit Size and Order Matter)

Fallout 76 uses a **nonlinear ratio** comparing your **Pre-Armor Damage** against the enemy's **Resistance After Penetration**:

- **Bigger hits pierce armor better**: Doubling your pre-armor damage does *more* than double your post-armor damage, because a larger hit also earns a higher `Armor retention` percentage (capped between `1.0%` and `99.0%` on standard health channels).
- **Physical buckets merge; elemental buckets stay separate**: If a weapon deals two Physical damage components that target standard Physical Damage Resistance, the engine sums them **before** running the armor curve once (marked `MERGED` on the HUD). By contrast, Physical, Energy, Fire, Cryo, and Poison channels each face their own resistance independently -- splitting `200` pre-armor damage into `100 Physical + 100 Energy` gives each half a smaller numerator against its respective resistance than one consolidated `200` hit.
- **Full-shot, pre-falloff damage enters armor**: Neither `Range retention R` nor `Projectile Count (N)` has been applied yet! A 5-beam `Beam Splitter` laser tests the enemy's Energy Resistance using the **entire 5-beam Pre-Armor Damage**, not `1/5` of it.
- **Bypass channels**: If a special damage type has no resistance stat mapped in the engine, it bypasses the armor stage (`100.0%` retention, marked `BYPASS`).

<details>
<summary>Exact Nonlinear Armor Power Formula (Click to Expand)</summary>

For standard health-damage channels (`Physical`, `Energy`, `Fire`, `Frost`, `Electric`, `Poison`, and `Radiation`) with positive incoming pre-armor damage `D > 0` and post-penetration resistance `r`:

```text
denominator = ArmorFactor * r + ArmorBase

if denominator == 0:
    power = 0
else:
    power = ((DamageFactor * D + DamageBase) / denominator) ^ Exponent
    if RadiationExposure and double-radiation-resistance rule is enabled:
        power = power * power

if r > 0 or ArmorBase > 0:
    candidateReduction = 1 - power
else:
    candidateReduction = 0

reduction      = clamp(candidateReduction, MinReduction, MaxReduction)
armorRetention = 1 - reduction
PostArmor      = D * armorRetention
```

In live Fallout 76 sessions, the seven game-setting parameters typically evaluate to:
- `DamageFactor = 0.15`, `DamageBase = 0.0`
- `ArmorFactor = 1.0`, `ArmorBase = 0.0`
- `Exponent = 0.365`
- `MaxReduction = 0.99` (floor of `1.0%` retention), `MinReduction = 0.01` (ceiling of `99.0%` retention)

*(MCI always reads the active game settings from memory rather than hardcoding constants. Non-power resistance channels fall back to linear percentage reduction: `retention = 1 - clamp(r * 0.01, 0, 1)`.)*

</details>

---

### Stage 5: Target Incoming Multipliers (`EP36` and Per-Type Multipliers)

- **HUD Labels**: `EP36` (`Incoming Damage Multiplier EP36` in `Simple` mode) and `Pre-range` (`Pre-Range-Falloff Damage` in `Detailed` mode).
- **What happens here**: After armor mitigation finishes, the engine applies direct multipliers owned by the **target** (both general incoming weapon-damage multipliers and damage-type-specific incoming multipliers):
  - **Team & stealth debuffs on the enemy**: Legendary Perks such as `Taking One For The Team` (up to `1.400`) and `Follow Through` multiply your post-armor damage here -- making them true post-armor multipliers!
  - **Boss phase multipliers & shields**:
    - `Ultracite Terror`: Takes `1.500` incoming damage during its final low-health window (`<= 10%` HP).
    - `The Mothman Equinox`: Shadow cultists and event targets with the active shadow buff apply `0.750` (`25%` incoming reduction).
    - `The Inquisitionor`: Applies its active tier multiplier (`0.300`, `0.600`, or `0.900`).
    - `Epsilon Squad`: Applies `0.000` while shield generators are intact, returning to normal once destroyed.
    - `EN06 Guardian` & `Ultracite Titan`: MCI evaluates `EN06 Guardian`'s melee-immunity shield gate (allowing ranged predictions through while blocking melee) and `Ultracite Titan`'s `10%` HP phase-lock gate.
  - **What happened to Earle's and the Queen's old 70%--80% hidden damage reductions?** In current retail Fallout 76 (`1.7.28.11`), the legacy flat percentage damage-reduction effects on `Earle Williams` (`Wendigo Colossus`), `Scorchbeast Queen`, `Ultracite Titan`, `Blue Devil`, and `Ogua` are no longer active under the modern creature balance curves. You are not missing a hidden `0.20` multiplier when fighting Earle -- his tankiness now comes from his high health pool and normalized-level resistances in Stage 4.

Summing all health-contributing channels after Stage 5 produces **`Pre-Range-Falloff Damage`**.

---

### Stage 6: Range Damage Retention (`R`) and Projectile Split (`N`)

- **HUD Labels**: `Distance` / `VATS range` (`VATS Effective Distance`), `Range retention R` (`Range Damage Retention R`), `Damage / shot` (`Predicted Damage per Shot`), and `Damage / projectile` (`Predicted Damage per Projectile`).
- **How it works**:
  1. **Range Damage Retention (`R`)**: Inside your weapon's effective minimum range (after range-extending mods and Perks like `Long Shot`, `Crack Shot`, or `Love the Spread`), `R` is `100.0%`. Beyond minimum range, `R` smoothly decays along the weapon's range curve down to its maximum-range floor (often `20.0%`--`50.0%`).
  2. **Final Whole-Shot & Per-Projectile Totals**:
     ```text
     Predicted Damage per Projectile = (Pre-Range-Falloff Damage * R) / N
     Predicted Damage per Shot       = Predicted Damage per Projectile * N
     ```
     - **`Predicted Damage per Projectile`** (`Damage / projectile`) corresponds to a **single floating damage number** popping off an enemy per pellet/beam.
     - **`Predicted Damage per Shot`** (`Damage / shot`) is the combined direct-hit total if all `N` projectiles land on the selected body part.

---

## 6. Worked Example: 5-Beam Ultracite Laser vs. Armored Boss

Every number below is computed directly by MCI's exact 32-bit floating-point combat math pipeline using live Fallout 76 armor settings (`DamageFactor = 0.15`, `Exponent = 0.365`, `MinReduction = 0.01`, `MaxReduction = 0.99`).

### Setup

- **Weapon**: Level 50 `Ultracite Laser` with `Aligned Sniper Barrel` and `Beam Splitter` (`Projectile Count (N) = 5`).
- **Base Damage (`B`)**: `B [default]: 0.00`, `B [Energy]: 151.00`.
- **Additive Bonuses (`A` and `q`)**:
  - `A = 2.050` (`1.000` base + `0.500` from `Number Cruncher` at 25 AP + `0.200` from `Down Ranger` + `0.100` from `Tenderizer` stacks + `0.250` from `Aristocrat's`).
  - `q = 0.200` (`+20%` Energy bonus from `Science!`), giving `A + q = 2.250`.
- **Multiplicative Factor (`M`)**: `1.150` (`+15%` multiplicative weapon bonus).
- **Target & Weak Point (`W`)**: Aiming at a boss's **Head** (`W0 = 2.000`) with `Faulty Spots` (`* 1.15` weak-point damage) -> `W = 2.300`.
- **Target Resistance & Penetration**: Boss has `350.00` Energy Resistance; Rank 2 `Tank Killer` (`40%` penetration, `* 0.60`) reduces it to `210.00`.
- **Target Incoming Multiplier (`EP36`)**: Rank 4 `Taking One For The Team` active on the boss -> `1.400`.
- **Distance (`R`)**: Target is past minimum range, giving `Range retention R = 80.0%` (`0.800`).

### Step-by-Step Walkthrough

| Pipeline Step | Calculation | Exact Float32 | HUD Display |
| :--- | :--- | ---: | :--- |
| **1. Base Damage** | Level 50 curve `87` -> Sniper `117` -> Splitter `151` | `151.000000` | `B [Energy]: 151.00 ~` |
| **2. Additive + Typed (`A + q`)** | `2.050 + 0.200` | `2.250000` | `A: 2.050 ~` / `q: 0.200` |
| **3. Pre-Armor Damage** | `151.00 * 2.250 * 1.150 (M) * 2.300 (W)` | `898.638855` | `Pre-armor: 898.64` |
| **4A. Armor Penetration** | `350.00 * 0.60` (`Tank Killer`) | `210.000015` | `After penetration: 210.00` |
| **4B. Armor Retention** | Nonlinear curve: `898.638855` vs `210.00` resistance | `0.850593` | `Armor retention: 85.1%` |
| **4C. Post-Armor Damage** | `898.638855 * 0.85059315` | `764.376038` | `Post-armor: 764.38` |
| **5. Target Incoming (`EP36`)** | `764.376038 * 1.400` (`Taking One For The Team`) | `1070.126465` | `Pre-range: 1070.13` |
| **6A. Per-Projectile Result** | `(1070.126465 * 0.800) / 5` | `171.220245` | `Damage / projectile: 171.22 ~` |
| **6B. Whole-Shot Result** | `171.220245 * 5` | `856.101196` | `Damage / shot: 856.10 ~` |

> **Why Stage Order Matters So Much**: Suppose you mistakenly divided by `5` projectiles and applied `80.0%` range falloff *before* checking armor (`898.64 * 0.80 / 5 = 143.78` per beam against `210.00` Energy Resistance). In the exact same armor formula, a `143.78` hit only achieves **`43.6%` armor retention** instead of **`85.1%`**, dropping the result to `87.71` per beam (`438.56` total) -- nearly **half** of the true `171.22` per beam (`856.10` total)!

### Bonus Comparison: What If Damage Is Split Across Physical + Energy?

Using the exact same character multipliers (`A = 2.050`, `M = 1.150`, `W = 2.300`, `EP36 = 1.400`, `R = 80.0%`, `N = 5`), suppose a dual-type 5-pellet plasma weapon deals `B [Physical] = 90.00` (`q = 0.000`, `After penetration = 120.00`) and `B [Energy] = 90.00` (`q = 0.200` from `Science!`, `After penetration = 90.00`):

- **Physical channel**: `Pre-armor = 488.00` -> `Armor retention = 83.5%` -> `Post-armor = 407.44` -> `Pre-range = 570.42` -> **`91.27` per projectile** (`456.34` across 5 projectiles).
- **Energy channel**: `Pre-armor = 535.61` -> `Armor retention = 95.9%` -> `Post-armor = 513.87` -> `Pre-range = 719.42` -> **`115.11` per projectile** (`575.54` across 5 projectiles).
- **Combined HUD Totals**: `Damage / projectile: 206.38 ~` and `Damage / shot: 1031.88 ~`. Each damage type is mitigated only by its own resistance channel before combining at the end.

---

## 7. What MCI Does NOT Include

When comparing MCI's numbers against floating combat text in game, keep these intentional boundaries in mind:

- **VATS Criticals and Sneak Attacks**: MCI predicts your baseline non-critical, non-sneak shot.
- **Explosive & Area Splash Damage**: 2-star Explosive legendary hits, launchers, and splash secondaries spawn separate explosion damage events outside this direct-hit total.
- **Damage Over Time (DoT)**: Bleeding, Poison clouds, and Burning ticks (such as the fire DoT attached to a `Severe Beta Wave Tuner`) tick separately on the server.
- **Weapon Charge Multipliers**: Charging weapons (such as Gauss weapons or charging laser sniper barrels) display their uncharged baseline factor in `M`; live per-shot hold-time progress is not wired into the HUD.
- **Special Boss Outfit / Absorption Exceptions**:
  - `The Oversearer` (`Head Hunt` boss): Its conditional `1.5x` bonus damage taken from players wearing specific Vault-Tec attire is intentionally skipped so normal combat never deadlocks on `-- [EP36]`.
  - **4-star Absorbing bosses**: If a 4-star legendary boss rolls Ballistic or Melee Absorption and you aim at it with that exact matching weapon family, MCI blocks with `-- [EP36]` rather than guessing non-zero damage against an absorbing target.
- **Pellet Spread, Blocking, Reflection, and Server Latency**: In live play, individual `Beam Splitter` or shotgun pellets can miss the selected VATS part, strike adjacent limbs, or suffer server-side lag.

---

## 8. Quick Reference: Common HUD Badges & Error Codes

| Symbol / Code | Plain-English Meaning |
| :--- | :--- |
| `~` / `ESTIMATE` | Normal pre-shot estimate using your currently equipped weapon and selected VATS part. |
| `MERGED` | Multiple Physical damage sources were combined before running one Physical armor calculation. |
| `BYPASS` | That damage type has no resistance stat mapped and bypasses the armor stage (`100.0%` retention). |
| `STALE` | The last valid sample is more than `2000 ms` old; dynamic numbers revert to `--` until refreshed. |
| `[T01]` | No non-player Actor is currently locked in VATS (players/PvP targets are excluded). |
| `[W01]` / `[W02]` | No weapon equipped (`W01`), or the equipped weapon is not a supported ranged gun (`W02`, e.g., melee or thrown). |
| `[W03]` | VATS body-part mapping or a required limb condition could not be resolved. |
| `[R02]` | Your weapon, mods, or target changed mid-sample; clears automatically on the next `100 ms` poll. |
| `[RES01]` | Target effective resistance could not be verified (for example, an unmodeled armor effect or quest alias). |
| `[EP36]` | Target has an unresolved incoming-damage modifier or active immunity/absorption gate. |
| `[C01]` | A required Perk condition or attack-context input could not be evaluated safely. |

<details>
<summary>Appendix: Internal Identifiers Shown in Detailed & Diagnostic Modes (Click to Expand)</summary>

If you switch `MoreCombatInfo.ini` to `Detailed` or `Diagnostic` mode, or inspect `.jsonl` logs, MCI preserves the engine's internal Entry Point (`EP`) and Hypothesis (`H`) identifiers for bug reporting:

- **`EP35`** (`Weapon Damage Multiplier EP35`): Outgoing multiplicative weapon-damage Entry Point folded into `M`.
- **`EP167`** (`EP167 additive fold`): Outgoing weapon damage-bonus Entry Point folded into common `A`.
- **`EP204` / `EP196`** (`EP204 / EP196 Body Part Modifiers`): Attacker weak-point multiplier (`EP204`, applied only when `W0 > 1`) and target body-part damage modifier (`EP196`) used to turn `W0` into `W`.
- **`EP37`** (`After penetration` badge `EP37`): Attacker armor-penetration Entry Point (`Tank Killer`, `Anti-armor`, mods) applied to target resistance before the armor curve.
- **`EP36` / `EP94`**: Target-owned general incoming weapon-damage multiplier (`EP36`) and damage-type-specific incoming multiplier (`EP94`), applied after armor and before `R / N`.
- **`H01`--`H06`** (`Active assumptions` in `Diagnostic` mode):
  - `H01`: Uses baseline `1.0` ranged direct-hit seeds without requiring a live projectile impact event.
  - `H02` / `H03`: Reserved for explicit sneak/critical test contexts (inactive during live non-sneak, non-critical HUD polling).
  - `H04`: Marks verified zero-value weapon-category stats vs. unread stats.
  - `H05`: Uses your currently selected VATS body part as the predicted hit location for torso (`Center Masochist`) and appendage (`EP200`) additive bonuses.
  - `H06`: Assumes the random magazine-end `Last Shot` legendary effect does not proc on the baseline prediction.

</details>
