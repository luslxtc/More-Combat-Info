#pragma once

namespace MoreCombatInfo { inline constexpr char defaultEnglish[] = R"MCI_TEXT(
; More Combat Info - English language resource
; This file is fixed to en-US for this build. Language switching is not implemented.

[Application]
title=More Combat Info

[Hud]
title=More Combat Info
read_only=READ-ONLY GAME DATA
estimate=ESTIMATE | ~ assumed input
page=Page
more=More rows in the INI

[Mode]
Simple=Simple
Detailed=Detailed
Diagnostic=Diagnostic

[Status]
ready=READY
estimate=ESTIMATE
unknown=UNKNOWN
measured=CALCULATED

[Value]
scenario=Ordinary ranged, non-sneak, non-critical direct attack (specified prediction, not detected Hit)

[Status]
factor=FACTOR
raw=RAW
not_applicable=N/A
ep37=EP37
bypass=BYPASS
merged=MERGED
verified=VERIFIED
failed=FAILED
pass=PASS
live=LIVE
stale=STALE
none=None
assumed=ASSUMED
enabled=Enabled
disabled=Disabled
estimate_only=PREDICTIONS ARE ESTIMATES, NOT OBSERVED HITS

[Group]
RangeRetention=Range Damage Retention R
BaseDamage=Base Damage B
Additive=Additive Damage Factor A
Multiplicative=Multiplicative Damage Factor M
BodyPart=Body Part Damage Multiplier W
ArmorRetention=Armor Damage Retention
IncomingEP36=Incoming Damage Multiplier EP36
PerProjectile=Predicted Damage per Projectile
PerShot=Predicted Damage per Shot
EP35=Weapon Damage Multiplier EP35
RawBodyPart=Base Body Part Multiplier W0
ResistanceBefore=Resistance Before Penetration
ResistanceAfter=Resistance After Penetration
EP94=Damage-Type Incoming Multiplier EP94
PreArmor=Pre-Armor Damage
PostArmor=Post-Armor Damage
PreRange=Pre-Range-Falloff Damage
VATSDistance=VATS Effective Distance
TypeAdditive=Damage-Type Additive Bonus q
FormIds=Player / Target / Weapon FormID
SelectedPart=Selected Body Part & Index
WeaponDiscriminator=Weapon Type Discriminator
AttackContext=Attack Context & Assumptions
ProjectileCount=Projectile Count (N)
StrictAM=Strict A / M
Seeds=A / M Seeds
AdditiveContributions=Additive Damage Contributions
MultiplicativeFactors=Multiplicative Damage Factors
BodyPartModifiers=EP204 / EP196 Body Part Modifiers
ResistanceContributions=Resistance Contributions
ImageValidation=Game Version & Image Validation
MemoryReads=Memory Read Count & Bytes
Guards=Guard Count & Consistency
Sampling=Sampling Duration & Data Age
Errors=Error Codes & Failure Reasons

[Field]
range_retention=Range Damage Retention R
base_default=Base damage B: default
a_candidate=A, candidate calculation
m_candidate=M, candidate calculation
body_part=Body Part Damage Multiplier W
armor_unavailable=Armor retention
ep36=Incoming Damage Multiplier EP36
per_projectile=Predicted Damage per Projectile
per_shot=Predicted Damage per Shot
ep35=Weapon Damage Multiplier EP35
w0=Base Body Part Multiplier W0
pre_armor_unavailable=Pre-Armor Damage
post_armor_unavailable=Post-Armor Damage
pre_range_unavailable=Pre-Range-Falloff Damage
vats_distance=VATS Effective Distance
q_default=Damage-Type Additive Bonus q: default
player_id=Player FormID
target_id=Target FormID
weapon_id=Weapon FormID
module=Image module base
selected_part=Canonical selected part
vats_index=VATS selection index
vats_slot=VATS target slot
discriminator=Weapon Type Discriminator
scenario=Attack scenario
assumptions=Active assumptions
projectiles=Projectile Count (N)
strict_a=Strict A
strict_m=Strict M
strict_a_seed=Strict A seed
strict_m_seed=Strict M seed
estimate_a_seed=Estimate A seed
estimate_m_seed=Estimate M seed
w_raw=W0 raw part multiplier
w_ep204=After source EP204
w_ep196=After target EP196
w_final=Final W
image_version=Game version
image_hash=Expected executable SHA-256
image_module=Loaded module base
image_size=SizeOfImage
reads_total=All passes (reads / bytes)
reads_strict=Strict pass (reads / bytes)
reads_estimate=Estimate pass (reads / bytes)
reads_body_part=Body-part pass (reads / bytes)
reads_incoming=Incoming pass (reads / bytes)
reads_range=Range pass (reads / bytes)
reads_distance=Distance identity pass (reads / bytes)
guards_total=Retained Guards
guards_duplicates=Duplicate checks
guards_changes=Detected data changes
guards_unknown=Unknown conditions
guards_consistency=Guard consistency
sample_duration=Sampling duration
sample_age=Data age
sample_tick=Data timestamp
resistance_contributions_unavailable=Resistance contributions
resistance_unavailable=Resistance
ep94_unavailable=Damage-Type Incoming Multiplier EP94
failure_section=Read failure
av_failure=Actor Value failure
target_failure=Target-state failure
guard_failure=Guard failure
strict_failure=Strict pass failure
estimate_failure=Estimate pass failure
incoming_failure=Incoming pass failure

[A]
seed=A seed
firing=Firing factor contribution
ap=AP damage contribution
power=Power-attack contribution
proximity=Near / far contribution
received=Target DamageReceived contribution
state=Target state contribution
part=Selected-part contribution
consecutive=Consecutive-hit contribution
ep167=EP167 additive fold

[M]
seed=M seed
source_scale=sourceScale
ep35=EP35
weapon_index=Weapon index factor
weapon_effect=Weapon effect factor
attack_damage=AttackDamageMult
pvp=PvP factor
shot_count=Shot-count factor
fsource=Fsource
target=Target late factor
context=Attack context factor
sneak=Sneak factor
critical=Critical factor

[Resistance]
primary=Primary template contribution
secondary=Secondary template contribution
effects=Active-effect contribution
equipment=Equipment contribution
scale=Resistance sourceScale
before_ep37=Before EP37
after_ep37=After EP37

[Error]
final=Final prediction
additive_strict=Strict A
multiplicative_strict=Strict M
additive_estimate=Estimate A
multiplicative_estimate=Estimate M
mseed=M seed
source_scale=sourceScale
body_part=Body Part W
ep36=EP36
ep94=EP94
resistance=Resistance
damage_type=Damage type
ep94_type=Typed EP94
base_type=Typed base damage
q_type=Typed q
range=Distance R/N
none=No active errors
primary_reason=Primary resistance failure

; Parameter error descriptions. Technical IDs and assumption labels are preserved.
D01=Damage-type identity, list, or resistance AV unavailable.
D02=Base-damage level, curve, keyword gate, or injection unresolved.
EP35=EP35 condition, operation, or curve unresolved.
EP36=Target EP36 condition, operation, or curve unresolved.
EP37=Target EP37 candidate, condition, operation, or value unresolved.
EP94=Target EP94 condition, operation, or curve unresolved.
EP167=EP167 condition, operation, or curve unresolved.
F01=The direct-hit candidate chain has an incomplete or conflicting bucket.
IMM01=Target immunity is not modeled.
M01=Weapon attack-index factor unresolved.
M02=Fsource provider or value unresolved.
M03=Target late multiplier unresolved.
M04=Native sourceScale condition, selector, or value unresolved.
N01=Nonfinite or incomplete calculation.
OFF=Display or sampling is disabled.
P01=No verified local player.
PROJ=Projectile count unavailable.
R01=Incomplete memory read.
R02=Equipment, target, or sampled inputs changed.
R03=A bounded read or Guard budget was exceeded.
R04=Stage-3 range R/N unavailable.
RES01=Effective resistance or armor input unavailable.
T01=Select a non-player Actor in VATS.
T02=Target-state or near/far contribution unresolved.
V01=Unsupported game version or image identity.
W01=Equipped weapon unavailable.
W02=Weapon discriminator is outside the supported gun profile.
W03=Required body-part input unresolved.
WAIT=Waiting for a background sample.
A01=Strict attack seed is unresolved.
AP01=AP damage input unavailable.
AV01=Actor Value input unavailable.
C01=Required condition or attack context unresolved.

)MCI_TEXT"; }
