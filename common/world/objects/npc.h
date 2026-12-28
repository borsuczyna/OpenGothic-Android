#pragma once

#include "graphics/mesh/pose.h"
#include "graphics/mesh/animation.h"
#include "graphics/meshobjects.h"
#include "graphics/mdlvisual.h"
#include "game/gametime.h"
#include "game/movealgo.h"
#include "game/inventory.h"
#include "game/fightalgo.h"
#include "game/damagecalculator.h"
#include "game/gamescript.h"
#include "physics/dynamicworld.h"
#include "world/aiqueue.h"
#include "world/fplock.h"
#include "world/waypath.h"

#include <cstdint>
#include <string>

#include <zenkit/addon/daedalus.hh>

class Interactive;
class WayPoint;

class Npc final {
  public:
    using JumpStatus = MoveAlgo::JumpStatus;

    enum GoToHint : uint8_t {
      GT_No,
      GT_Way,
      GT_NextFp,
      GT_Enemy,
      GT_Item,
      GT_Point,
      GT_EnemyG, //deprecated
      GT_Flee,
      };

    enum HitSound : uint8_t {
      HS_NoSound = 0,
      HS_Dead    = 1
      };

    enum CastState : uint8_t {
      CS_NoCast      = 0,
      CS_Finalize    = 1,

      CS_Invest_0    = 16,
      CS_Invest_1    = 17,
      CS_Invest_2    = 18,
      CS_Invest_3    = 19,
      CS_Invest_4    = 20,
      CS_Invest_5    = 21,
      CS_Invest_6    = 22,
      CS_Invest_Last = 31,

      CS_Cast_0      = 32,
      CS_Cast_1      = 33,
      CS_Cast_2      = 34,
      CS_Cast_3      = 35,
      CS_Cast_Last   = 47,

      CS_Emit_0      = 48,
      CS_Emit_Last   = 63,
      };

    enum BeginCastResult : uint8_t {
      BC_No,
      BC_NoMana,
      BC_Cast,
      BC_Invest,
      };

    using Anim = AnimationSolver::Anim;

    Npc(World &owner, size_t instance, std::string_view waypoint, NpcProcessPolicy aiPolicy = NpcProcessPolicy::AiNormal);
    Npc(const Npc&)=delete;
    ~Npc();

    void       save(Serialize& fout, size_t id, std::string_view directory);
    void       load(Serialize& fout, size_t id, std::string_view directory);
    void       postValidate();

    void       drawVobBox(DbgPainter& p) const;
    void       drawVobRay(DbgPainter& p, const Npc& npc) const;

    bool       setPosition (float x,float y,float z);
    bool       setPosition (const Tempest::Vec3& pos);
    void       setDirection(const Tempest::Vec3& pos);
    void       setDirection(float rotation);
    void       setDirectionY(float rotation);
    void       setRunAngle  (float angle);
    /// A diagonal walk of the player (gamepad): the way goes this many degrees off the direction of the hero, the body turns to it
    void       setMoveYaw   (float angle);
    float      moveYaw() const { return moveYawDeg; }
    float      moveYawRad() const { return moveYawDeg*0.017453293f; }

    auto       transform()  const -> Tempest::Matrix4x4;
    auto       position()   const -> Tempest::Vec3;
    auto       cameraBone(bool isFirstPerson = false) const -> Tempest::Vec3;
    auto       cameraMatrix(bool isFirstPerson = false) const -> Tempest::Matrix4x4;
    float      rotation() const;
    float      rotationRad() const;
    void       syncCompatTrafo();
    float      rotationY() const;
    float      rotationYRad() const;
    float      runAngle() const { return runAng; }
    float      fatness() const { return bdFatness; }
    Bounds     bounds() const;
    auto       bBox() const -> const Tempest::Vec3*;
    auto       bBoxCol() const -> const Tempest::Vec3*;

    void       stopDlgAnim();
    void       clearSpeed();
    bool       resetPositionToTA(bool timeSet = false);
    /// A character who waits at the dead point (TOT: the scripts hide the characters there) and gets a routine somewhere in the world appears
    /// at the point of the routine: the way point of the dead point is not connected to the world and he would never get anywhere.
    void       leaveDeadPoint(std::string_view wp);

    void       setProcessPolicy(NpcProcessPolicy t);
    auto       processPolicy() const -> NpcProcessPolicy { return aiPolicy; }
    /// a quiet state of an animal (ZS_MM_Rtn_Roam, ZS_MM_Rtn_Rest, ...): its loop plays the random animations
    bool       isAmbientAnimalState() const;

    bool       isPlayer() const;

    /// Number of the character in the world: it is the same on every machine that has loaded the same world,
    /// and does not change when the others are removed. Co-op mods tell the characters apart by it.
    uint32_t   uid() const { return npcUid; }
    void       setUid(uint32_t uid) { npcUid = uid; }

    /// The overlays (mds of the animations) of the character and its armor, which a mod can tell to the other games
    std::vector<std::string> overlayNames() const;
    void       setPuppetOverlays(const std::vector<std::string>& names);
    size_t     armorInstance();
    void       setPuppetArmor(size_t item);

    /// A puppet is moved from outside (by a mod): the script, the AI and the physics do not drive it.
    /// The animation follows the movement.
    void       setPuppet(bool on);
    bool       isPuppet() const { return puppet; }

    /// The character of a player of another game (co-op): the characters of the world notice it like the player
    void       setRemotePlayer(bool on) { remotePlayer = on; }
    bool       isRemotePlayer() const { return remotePlayer; }
    /// Another game says that a character of this world has been hit by its player (the avatar is the attacker)
    void       hurtBy(Npc& attacker, int32_t damage);
    void       tickPuppet(uint64_t dt);

    /// What the character plays and the weapon in its hand, to tell the other games
    struct AnimLayer {
      std::string name;
      uint32_t    elapsed = 0;
      uint8_t     comb    = 0;
      uint32_t    bs      = 0;
      };
    std::vector<AnimLayer> animationLayers() const;
    /// A puppet plays what its owner plays. An empty list gives the animation back to the walking by the movement.
    size_t     setPuppetAnimation(const std::vector<AnimLayer>& layers);
    /// A puppet holds the weapon that its owner holds (the item is the melee weapon of W1H and W2H)
    void       setPuppetWeapon(WeaponState ws, size_t item);
    size_t     meleeWeaponInstance();
    size_t     rangedWeaponInstance();
    /// A puppet carries the weapons that its owner carries, also when they are not drawn
    void       setPuppetEquipment(size_t melee, size_t ranged);
    /// A player has started to talk to the puppet or to do something else with it: the mod gives the character
    /// back to the game for a while, because the script and the AI are needed for it
    bool       takePuppetInteraction();
    /// A player has finished off the puppet (it was unconscious): the mod tells the owner, who does it
    bool       takePuppetFinish();
    /// The owner finishes off an unconscious character
    void       finishOff();
    /// A puppet is unconscious when its owner is
    void       setPuppetUnconscious(bool on);
    void       debugUnconscious(bool on);
    /// The damage that a puppet has got is not taken, the mod learns about it and tells the owner of the character
    int32_t    takePuppetDamage();
    /// The owner of the puppet says how healthy it is
    void       puppetSetHealth(int32_t hp);

    void       setWalkMode(WalkBit m);
    void       setWalkStopChasm(bool enabled) { walkStopChasmEnabled = enabled; }
    bool       walkStopChasm() const { return walkStopChasmEnabled; }
    WalkBit    walkMode() const;
    void       tick(uint64_t dt);
    void       tickAnimationTags();
    void       tickRandomAni();
    bool       startClimb(JumpStatus jump);

    auto       world() -> World&;

    auto       centerPosition() const -> Tempest::Vec3;
    auto       collosionCenter() const -> Tempest::Vec3;
    Npc*       lookAtTarget() const;
    auto       portalName() -> std::string_view;
    auto       formerPortalName() -> std::string_view;

    float      qDistTo(const Tempest::Vec3 pos) const;
    float      qDistTo(const WayPoint* p) const;
    float      qDistTo(const Npc& p) const;
    float      qDistTo(const Interactive& p) const;
    float      qDistTo(const Item& p) const;
    auto       fightDistanceTo(const Npc& npc) const -> Tempest::Vec3;
    auto       fightPoint() const -> Tempest::Vec3;
    // DIAGNOSTICS of the range of the fight: the distance from the fight point to the box of the collision of the other character (the plane XZ, 0 inside it)
    float      fightDistanceToBox(const Npc& npc) const;
    std::string fightBodyInfo() const;

    /// lod: the shortest time (ms) between two updates of the skeleton, 0 every frame (see WorldObjects::updateAnimation)
    void       updateAnimation(uint64_t dt, bool force = false, uint64_t lod = 0);
    /// the skeleton may be updated less often: not the player, no weapon drawn, alive and not in a fight (the bones of the
    /// hands and of the head are read for the spells and the items)
    bool       allowsAnimationLod() const;
    void       updateTransform();

    std::string_view displayName() const;
    auto       displayPosition() const -> Tempest::Vec3;
    void       setVisual    (std::string_view visual);
    void       setVisual    (const Skeleton*  visual);
    bool       hasOverlay   (std::string_view sk) const;
    bool       hasOverlay   (const Skeleton*  sk) const;
    void       addOverlay   (std::string_view sk, uint64_t time);
    void       addOverlay   (const Skeleton*  sk, uint64_t time);
    void       delOverlay   (std::string_view sk);
    void       delOverlay   (const Skeleton*  sk);

    bool       toggleTorch();
    void       setTorch(bool use);
    bool       isUsingTorch() const;

    void       setVisualBody (int32_t headTexNr, int32_t teethTexNr,
                              int32_t bodyVer, int32_t bodyColor,
                              std::string_view body, std::string_view head);
    void       updateArmor   ();
    void       setSword      (MeshObjects::Mesh&& sword, Effect&& fx = Effect());
    void       setRangedWeapon(MeshObjects::Mesh&& bow, Effect&& fx = Effect());
    void       setShield     (MeshObjects::Mesh&& shield);
    void       setMagicWeapon(Effect&& spell);
    void       setSlotItem   (MeshObjects::Mesh&& itm, std::string_view slot);
    void       setStateItem  (MeshObjects::Mesh&& itm, std::string_view slot);
    void       setAmmoItem   (MeshObjects::Mesh&& itm, std::string_view slot);
    void       clearSlotItem (std::string_view slot);
    void       setDecor      (MeshObjects::Mesh&& itm, std::string_view slot);
    bool       clearDecor    (std::string_view slot);
    void       setPhysic     (DynamicWorld::NpcItem&& item);
    void       setFatness    (float f);
    void       setScale      (float x,float y,float z);

    bool       setAnim(Anim a);
    auto       setAnimAngGet(Anim a) -> const Animation::Sequence*;
    auto       setAnimAngGet(Anim a, uint8_t comb) -> const Animation::Sequence*;
    void       setAnimRotate(int rot);
    bool       setAnimItem(std::string_view scheme, int state);
    void       stopAnim(std::string_view ani);
    void       startFaceAnim(std::string_view anim, float intensity, uint64_t duration);
    bool       stopItemStateAnim();
    bool       hasAnim(std::string_view scheme) const;
    bool       hasAnim(Anim a) const;
    bool       hasSwimAnimations() const;
    bool       isFinishingMove() const;

    auto       animMoveSpeed(uint64_t dt) const -> Tempest::Vec3;

    bool       isJumpAnim() const;
    bool       isJumpStartAnim() const;
    bool       isFlyAnim() const;
    /// a script drives the character with commands of the queue (the cutscenes of the mods): the player does not control him. A queue
    /// that does not move for a minute does not hold him.
    bool       isScriptDriven();
    /// a jump of a cutscene of a mod (T_CUTSCENEJUMP_START): the character goes off the edge, the careful walk does not stop him
    bool       isCutsceneJump() const;
    bool       isFalling() const;
    bool       isFallingDeep() const;
    float      falldownHeight() const;
    bool       isSlide() const;
    bool       isInAir() const;
    bool       isJump() const;
    bool       isJumpUp() const;
    /// the state of the movement (MoveAlgo::State), for the checks of the mods console (debug.heroMove)
    int        moveState() const;
    bool       isStanding() const;
    bool       isSwim() const;
    bool       isInWater() const;
    bool       isDive() const;
    bool       isCasting() const;

    void       setTalentSkill(Talent t,int32_t lvl);
    int32_t    talentSkill(Talent t) const;

    void       invalidateTalentOverlays(Talent t);
    void       invalidateTalentOverlays();

    void       setTalentValue(Talent t,int32_t lvl);
    int32_t    talentValue(Talent t) const;
    int32_t    hitChance(Talent t) const;

    void       setRefuseTalk(uint64_t milis);
    bool       isRefuseTalk() const;

    int32_t    mageCycle() const;
    bool       canSneak() const;
    int32_t    attribute (Attribute a) const;
    void       changeAttribute(Attribute a, int32_t val, bool allowUnconscious, const Npc* attacker = nullptr);
    int32_t    protection(Protection p) const;
    void       changeProtection(Protection p, int32_t val);

    uint32_t   instanceSymbol() const;
    uint32_t   ownInstanceSymbol() const;  // ... also while the character has the shape of an animal
    uint32_t   guild() const;
    bool       isMonster() const;
    bool       isHuman() const;
    void       setTrueGuild(int32_t g);
    int32_t    trueGuild() const;
    int32_t    magicCyrcle() const;
    int32_t    level() const;
    int32_t    experience() const;
    int32_t    experienceNext() const;
    int32_t    learningPoints() const;
    int32_t    diveTime() const;
    int32_t    diveTimeLimit() const;
    int32_t    diveBreathLeft() const;
    void       setDiveBreath(int32_t limit, int32_t remaining);

    void      setAttitude(Attitude att);
    Attitude  attitude() const { return permAttitude; }

    bool      isFriend() const;

    void      setTempAttitude(Attitude att);
    Attitude  tempAttitude() const { return tmpAttitude; }

    void      startDialog(Npc& other);
    bool      startState(ScriptFn id, std::string_view wp);
    bool      startState(ScriptFn id, std::string_view wp, gtime endTime, bool noFinalize);
    void      clearState(bool noFinalize);
    BodyState bodyState() const;
    BodyState bodyStateMasked() const;
    bool      hasState(BodyState s) const;
    bool      hasStateFlag(BodyState flg) const;

    void      setToFightMode(const size_t item);
    void      setToFistMode();

    void      aiPush(AiQueue::AiAction&& a);
    void      aiWaitTillEnd(Npc& other);
    void      resumeAiRoutine();

    bool      canSwitchWeapon() const;
    bool      closeWeapon(bool noAnim);
    bool      drawWeaponFist();
    bool      drawWeaponMelee();
    bool      drawWeaponBow();
    bool      drawMage(uint8_t slot);
    bool      drawSpell(int32_t spell);
    auto      weaponState() const -> WeaponState;

    bool      canFinish(Npc &oth);
    void      fistShoot();
    bool      blockFist();
    bool      finishingMove();
    void      swingSword();
    bool      swingSwordL();
    bool      swingSwordR();
    bool      blockSword();
    auto      beginCastSpell() -> BeginCastResult;
    void      endCastSpell(bool playerCtrl = false);
    void      setActiveSpellInfo(int32_t info);
    int32_t   activeSpellLevel() const;
    bool      aimBow();
    bool      shootBow(Interactive* focOverride = nullptr);
    /// Diagnostic counter of projectiles actually created; resets on load.
    uint32_t  rangedShotCount() const { return rangedProjectiles; }
    bool      hasAmmunition() const;

    bool      isEnemy(const Npc& other) const;
    bool      isDead() const;
    // parked at the point TOT of the world (the scripts send there the characters that leave the story): it is in the rock and not in the game
    bool      isAtDeadPoint() const;
    bool      isLie() const;
    bool      isUnconscious() const;
    bool      isDown() const;
    bool      isAttack() const;
    bool      isTalk() const;

    bool      isAttackAnim() const;
    bool      isPrehit() const;
    bool      isImmortal() const;

    void      setPerceptionTime   (uint64_t time);
    void      setPerceptionEnable (PercType t, size_t fn);
    void      setPerceptionDisable(PercType t);

    bool      perceptionProcess(Npc& pl);
    bool      perceptionProcess(Npc& pl, Npc *victim, float quadDist, PercType perc);
    bool      hasPerc(PercType perc) const;
    uint64_t  percNextTime() const;

    auto      interactive() const -> Interactive* { return currentInteract; }
    bool      setInteraction(Interactive* id, bool quick=false);
    void      quitInteraction();
    void      processDefInvTorch();

    auto      detectedMob() const -> Interactive*;
    void      setDetectedMob(Interactive* id);

    bool      isInState  (ScriptFn stateFn) const;
    std::string_view stateName() const { return aiState.funcIni.isValid() ? std::string_view(aiState.hint) : std::string_view("none"); }
    bool      isInRoutine(ScriptFn stateFn) const;
    bool      wasInState (ScriptFn stateFn) const;
    uint64_t  stateTime() const;
    void      setStateTime(int64_t time);

    void      addRoutine(gtime s, gtime e, uint32_t callback, std::string_view point);
    void      excRoutine(size_t callback);
    void      multSpeed(float s);

    bool      testMove(const Tempest::Vec3& pos);
    bool      tryMove(const Tempest::Vec3& dp);
    bool      tryMove     (const Tempest::Vec3& dp, DynamicWorld::CollisionTest& out);
    bool      tryTranslate(const Tempest::Vec3& to);
    bool      tryTranslate(const Tempest::Vec3&         to,
                           DynamicWorld::CollisionTest& out);

    JumpStatus tryJump();
    bool       isGothic1Hero() const;
    bool       hasWayForRunJump() const;
    bool      hasCollision() const { return physic.hasCollision(); }

    void      startDive();
    void      transformBack();
    /// A transformation spell (a beetle, ...) is on: the key Enter turns the character back
    bool      isTransformed() const;
    bool      isTransformedBySpell() const { return transformSpl!=nullptr; }
    // The control of the player (the spell Control): the state of the script is put aside, as the player moves only an npc without a state
    void      suspendState();
    void      finishSuspendedState();

    auto      dialogChoices(Npc &player, const std::vector<uint32_t> &except, bool includeImp) -> std::vector<GameScript::DlgChoice>;

    zenkit::INpc&                        handle() { return *hnpc; }
    const std::shared_ptr<zenkit::INpc>& handlePtr() const { return hnpc; }

    auto      inventory() const -> const Inventory& { return invent; }
    size_t    itemCount  (size_t id) const;
    Item*     activeWeapon();
    Item*     getItem    (size_t id);
    Item*     addItem    (size_t id, size_t amount);
    Item*     addItem    (std::unique_ptr<Item>&& i);
    bool      takeItem   (Item& i, bool animate = true);
    bool      headBlocked(const Tempest::Vec3& at) const;
    bool      columnBlocked(const Tempest::Vec3& at, float from, float to, bool objectsOnly) const;
    void      onWldItemRemoved(const Item& itm);
    void      delItem    (size_t id, uint32_t amount);
    uint8_t   quickSlotFor(size_t item) const;
    Item*     quickConsumable(uint8_t slot);
    void      useItem    (size_t item);
    void      useItem    (size_t item, uint8_t slotHint, bool force);
    void      equipItem  (size_t item);
    void      equipBestWeapon(ItmFlags category);
    void      setCurrentItem(size_t item);
    void      unequipItem(size_t item);
    void      addItem    (size_t id, Interactive& chest, size_t count=1);
    void      addItem    (size_t id, Npc& from,          size_t count=1);
    void      moveItem   (size_t id, Interactive& to,    size_t count=1);
    void      sellItem   (size_t id, Npc& to,            size_t count=1);
    void      buyItem    (size_t id, Npc& from,          size_t count=1);
    void      dropItem   (size_t id,                     size_t count=1);
    Item*     itemInSlot (std::string_view slot);
    bool      dropFromSlot(std::string_view slot);
    bool      isSpellActive(int32_t spell) const;
    const std::shared_ptr<zenkit::IItem>& torchItem() const;
    void      clearInventory();
    void      notifyItemTaken(Item* it);
    Item*     currentArmor();
    Item*     currentMeleeWeapon();
    Item*     currentRangedWeapon();
    Item*     currentShield();
    auto      mapWeaponBone() const -> Tempest::Vec3;
    auto      mapHeadBone() const -> Tempest::Vec3;
    auto      mapBone(std::string_view bone) const -> Tempest::Vec3;

    bool      turnTo  (float dx, float dz, bool noAnim, uint64_t dt);
    bool      rotateTo(float dx, float dz, float speed, AnimationSolver::TurnType anim, uint64_t dt);
    bool      whirlTo(float dx, float dz, float step, uint64_t dt);
    bool      isRotationAllowed() const;
    auto      playAnimByName(std::string_view name, BodyState bs) -> const Animation::Sequence*;
    void      alignLeanPosition();

    /// Mdl_ApplyRandomAni / Mdl_ApplyRandomAniFreq: while the animation `base` plays, one of its random animations
    /// is started from time to time (the average distance is `seconds`); they have to lead back to `base`.
    void      setRandomAni(std::string_view base, std::string_view ani);
    void      setRandomAniFreq(std::string_view base, float seconds);

    bool      checkGoToNpcdistance(const Npc& other);

    bool      isAiQueueEmpty() const;
    bool      isAiBusy() const;
    std::string debugAiQueue() const;
    /// The developer tool of the dialogs: the commands of the queue go through at once, without the waiting. The functions of the scripts
    /// that the queue calls (AI_Function) are called, the lines and the animations are checked.
    struct DrainReport final {
      int                      outputs = 0;
      int                      actions = 0;
      std::vector<std::string> issues;
      };
    void        debugDrainQueue(DrainReport& rep, int maxActions = 600);
    void      setOutputPipe(AiOuputPipe* p) { outputPipe = p; }
    bool      haveOutputPipe(const AiOuputPipe* p) const { return outputPipe==p; }
    void      clearAiQueue();

    auto      currentWayPoint() const -> const WayPoint* { return currentFp; }
    auto      currentTaPoint() const -> const WayPoint*;
    void      attachToPoint(const WayPoint* p);
    GoToHint  moveHint() const { return go2.flag; }
    void      clearGoTo();
    void      detachForScriptTeleport();
    bool      breakOffMob();
    bool      isInHurry() const;
    bool      standUpToFight();
    void      stopWalking();

    bool      canSeeNpc(const Npc& oth, bool freeLos, float extRange=0.f) const;
    bool      canSeeItem(const Item& it, bool freeLos, float extRange=0.f) const;
    bool      canSeeSource() const;
    bool      canRayHitPoint(const Tempest::Vec3 pos, bool freeLos = true, float extRange=0.f) const;
    bool      canRayHitPoint(const Tempest::Vec3 pos, float angOverride, float extRange=0.f) const;
    bool      canRayHitPoint(const Tempest::Vec3 self, const Tempest::Vec3 pos, float angOverride, float extRange=0.f) const;

    auto      canSenseNpc(const Npc& oth, bool freeLos, float extRange=0.f) const -> SensesBit;
    auto      canSenseNpc(const Tempest::Vec3 pos, bool freeLos, bool isNoisy, float extRange=0.f) const -> SensesBit;

    void      setTarget(Npc* t);
    Npc*      target() const;

    void      clearNearestEnemy();
    int32_t   lastHitSpellId() const { return lastHitSpell; }

    void      setOther(Npc* ot);
    void      setVictim(Npc* ot);

    bool      hasPendingDialogCall() const { return aiQueue.hasScriptCall(); }
    bool      hasPendingDialogClose() const { return aiQueue.hasAction(AI_StopProcessInfo); }
    bool      haveOutput() const;
    void      setAiOutputBarrier(uint64_t dt, bool overlay);

    bool      doAttack(Anim anim, BodyState bs);
    void      commitSpell();
    void      takeDamage(Npc& other, const Bullet* b);
    void      takeDamage(Npc& other, const Bullet* b, const VisualFx* vfx, int32_t splId);
    bool      isTargetableBySpell(TargetType t) const;

    void      emitSoundEffect(std::string_view sound, float range, bool freeSlot);
    void      emitSoundGround(std::string_view sound, float range, bool freeSlot);
    void      emitSoundSVM   (std::string_view sound);

    void      startEffect(Npc& to, const VisualFx& vfx);
    void      takeEffectDamage(Npc& source, int32_t damage, int32_t damageType, uint64_t delayMs);
    void      stopEffect (const VisualFx& vfx);
    void      dropWeapon();
    /// knocks the character out, as a hit of the attacker would
    void      dropUnconscious(Npc* attacker);
    /// degrees in a second
    float     turnSpeed() const;
    void      runEffect  (Effect&& e);

  private:
    struct Routine final {
      gtime            start;
      gtime            end;
      ScriptFn         callback;
      const WayPoint*  point = nullptr;
      std::string      fallbackName;

      std::string_view wayPointName() const;
      };

    enum TransformBit : uint8_t {
      TR_Pos  =1,
      TR_Rot  =1<<1,
      TR_Scale=1<<2,
      };

    struct AiState final {
      ScriptFn funcIni;
      ScriptFn funcLoop;
      ScriptFn funcEnd;
      uint64_t sTime   =0;
      gtime    eTime   =gtime::endOfTime();
      bool     started =false;
      uint64_t loopNextTime=0;
      const char* hint="";
      };

    struct Perc final {
      ScriptFn func;
      };

    struct GoTo final {
      GoToHint         flag = GoToHint::GT_No;
      Npc*             npc  = nullptr;
      const WayPoint*  wp   = nullptr;
      Tempest::Vec3    pos  = {};

      void             save(Serialize& fout) const;
      void             load(Serialize&  fin);
      Tempest::Vec3    target() const;
      bool             isClose(const Npc& self, float dist) const;

      bool             empty() const;
      void             clear();
      void             set(Npc* to, GoToHint hnt = GoToHint::GT_Way);
      void             set(const WayPoint* to, GoToHint hnt = GoToHint::GT_Way);
      void             set(const Item* to);
      void             set(const Tempest::Vec3& to);
      void             setFlee();
      };

    void      updateWeaponSkeleton();
    void      tickTimedEvt(Animation::EvCount &ev);
    void      tickRegen(int32_t& v,const int32_t max,const int32_t chg, const uint64_t dt);
    void      setViewPosition(const Tempest::Vec3& pos);
    bool      tickCast(uint64_t dt);
    float     spellAnimSpeed(const Item& spell) const;

    int       aiOutputOrderId() const;
    bool      performOutput(const AiQueue::AiAction &ai);

    auto      currentRoutine(bool assertWp = false) const -> const Routine&;
    gtime     endTime(const Routine& r) const;

    bool      implPointAt(const Tempest::Vec3& to);
    bool      implLookAtWp(uint64_t dt);
    bool      implLookAtNpc(uint64_t dt);
    bool      implLookAt (float dx, float dy, float dz, uint64_t dt);
    bool      implTurnAway(const Npc& oth, uint64_t dt);
    bool      implTurnToFai(const Npc& oth, uint64_t dt);
    bool      implTurnTo (const Npc& oth, uint64_t dt);
    bool      implTurnTo (const Npc& oth, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implTurnTo (const WayPoint* wp, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implTurnTo (float dx, float dz, AnimationSolver::TurnType anim, uint64_t dt);
    bool      implWhirlTo(const Npc& oth, uint64_t dt);
    void      implGoRound(uint64_t dt);
    bool      isNearMob(const Tempest::Vec3& pos) const;
    bool      implGoTo   (uint64_t dt);
    bool      implGoTo   (uint64_t dt, float destDist);
    bool      implAttack (uint64_t dt);
    bool      implAiTick (uint64_t dt);
    void      implAiWait (uint64_t dt);
    void      implAniWait(uint64_t dt);
    void      implFaiWait(uint64_t dt);
    void      implSetFightMode(const Animation::EvCount& ev);
    bool      implAiFlee(uint64_t dt);

    bool      setGoToLadder();

    bool      isPlayerEnabledState(const ::AiState& st) const;
    void      tickRoutine();
    void      tickAggroLeash();
    void      nextAiAction(AiQueue& queue, uint64_t dt);
    void      commitDamage();
    Npc*      updateNearestEnemy();
    Npc*      updateNearestBody();
    bool      isScriptedSparringHit(const Npc& attacker) const;
    bool      checkHealth(bool onChange, bool allowUnconscious);
    void      onNoHealth(bool death, HitSound sndMask);
    bool      hasAutoroll() const;
    bool      prepareTurn();
    void      stopWalkAnimation();
    void      takeDamage(Npc& other, const Bullet* b, const CollideMask bMask, int32_t splId, bool isSpell, const DamageCalculator::Damage* custom=nullptr);
    void      tickEffectHits();
    void      tickLooseWeapon();
    void      takeFallDamage(const Tempest::Vec3& fallSpeed);
    void      takeDrownDamage();

    void      dropTorch(bool burnout = false);

    void      saveAiState(Serialize& fout) const;
    void      loadAiState(Serialize& fin);
    void      saveTrState(Serialize& fout) const;
    void      loadTrState(Serialize& fin);

    static float angleDir(float x,float z);

    uint8_t   calcAniComb() const;
    uint64_t  perceptionTimeClampt() const;

    bool               isAlignedToGround() const;
    Tempest::Vec3      groundNormal() const;
    Tempest::Matrix4x4 mkPositionMatrix() const;

    World&                         owner;
    // main props
    std::shared_ptr<zenkit::INpc>  hnpc={};
    float                          x=0.f;
    float                          y=0.f;
    float                          z=0.f;
    float                          angle    = 0.f;
    float                          sz[3]={1.f,1.f,1.f};

    // visual props
    std::string                    body,head;
    int32_t                        vHead = 0, vTeeth = 0, vColor = 0;
    int32_t                        bdColor = 0;
    float                          bdFatness = 0;
    MdlVisual                      visual;

    // visual props (cache)
    uint8_t                        durtyTranform=0;
    uint64_t                       skeletonTick=0;   // when the skeleton was updated last (the LOD of the animation)
    Tempest::Vec3                  lastGroundNormal;

    DynamicWorld::NpcItem          physic;

    WalkBit                        wlkMode                 =WalkBit::WM_Run;
    bool                           walkStopChasmEnabled     =true;
    int32_t                        compatDiveLimit          =-1;
    int32_t                        compatDiveRemaining      =0;
    // the breath under water that is used, in ms (0: a whole breath). As oCNpc::ProcessNpc of the original: it grows by
    // the time under water and goes back at twice that rate out of it, so a breath does not come back at once
    int32_t                        breathUsed               =0;

    struct RandomAni {
      std::string              base;                 // upper case name of the animation that the random ones belong to
      std::vector<std::string> list;                 // upper case names
      std::vector<std::string> rejected;             // they do not lead back to the base one: not taken again from the scripts
      float                    freq    = 1.f;        // seconds
      std::string              playing;              // the random animation that runs now
      uint64_t                 nextAt  = 0;          // 0: not planned (the base animation does not play)
      };
    std::vector<RandomAni>         randomAni;
    int32_t                        trGuild                 =GIL_NONE;
    int32_t                        talentsSk[TALENT_MAX_G2]={};
    int32_t                        talentsVl[TALENT_MAX_G2]={};
    uint64_t                       refuseTalkMilis         =0;

    // attitude
    Attitude                       permAttitude=ATT_NULL;
    Attitude                       tmpAttitude =ATT_NULL;

    // perception
    uint64_t                       perceptionTime    =0;
    uint64_t                       perceptionNextTime=0;
    Perc                           perception[PERC_Count];

    // inventory
    Inventory                      invent;
    uint32_t                       quickItems[8] = {}; // item symbol + 1; zero is unbound
    bool                           invTorch = false;

    // last hit
    Npc*                           lastHit          = nullptr;
    char                           lastHitType      = 'A';
    uint64_t                       hurtTime         = 0;
    int32_t                        lastHitSpell     = 0;

    // spell cast
    CastState                      castLevel        = CS_NoCast;
    int32_t                        manaInvested     = 0;
    int32_t                        aiExpectedInvest = 1;
    size_t                         currentSpellCast = size_t(-1);
    uint64_t                       castNextTime     = 0;
    int32_t                        spellInfo        = 0;
    ScriptFn                       suspendedEnd;

    // transform-backshape
    struct TransformBack;
    std::unique_ptr<TransformBack> transformSpl;

    // ai state
    uint64_t                       aniWaitTime=0;
    bool                           stateEnding    = false;   // the end function of the state runs now
    uint64_t                       animRetrySince = 0;   // an animation of the queue that cannot start
    size_t                         aiLockSize = 0;    // the commands of a script that hold the player
    uint64_t                       aiLockTime = 0;
    size_t                         aiWatchSize = 0;   // progress of the queue seen by the characters that wait for it
    uint32_t                       aiWatchSync = 0;
    uint64_t                       aiWatchTime = 0;
    Tempest::Vec3                  jumpFrom = {};
    bool                           displacedFromMob = false;
    bool                           inPerception = false;   // the script of a perception runs (the new states are its reactions)
    uint64_t                       jumpUntil = 0;     // the jump of a cutscene lasts until then (ms of the world)     // where a jump of a cutscene started (AI_ForceFall)
    uint64_t                       goStuckTime=0;     // how long a walking character has not moved (the scenes of the mods)
    Tempest::Vec3                  goStuckPos = {};
    const WayPoint*                goStuckWp  = nullptr;   // ... on the way to this point
    float                          goStuckLeft=0;     // ... and the shortest way that was left to it
    Tempest::Vec3                  goMobStop  = {};    // the place of an object that he can not get any nearer to
    const WayPoint*                goRoundEnd  = nullptr;  // the end of the way round a wall to a character
    bool                           goRoundHero = false;    // ... to the player
    uint64_t                       waitTime=0;
    uint64_t                       faiWaitTime=0;
    uint64_t                       fallenTime=0; // when he fell to the ground, zero if he got up
    uint64_t                       outWaitTime=0;

    uint64_t                       aiOutputBarrier=0;
    NpcProcessPolicy               aiPolicy=NpcProcessPolicy::AiNormal;
    AiState                        aiState;
    ScriptFn                       aiPrevState;
    AiQueue                        aiQueue;
    AiQueue                        aiQueueOverlay;
    std::vector<Routine>           routines;

    Interactive*                   currentInteract=nullptr;
    Npc*                           currentOther   =nullptr;
    Npc*                           currentVictim  =nullptr;

    const WayPoint*                currentLookAt=nullptr;
    Npc*                           currentLookAtNpc=nullptr;
    Npc*                           currentTarget  =nullptr;
    Npc*                           nearestEnemy   =nullptr;
    uint64_t                       aggroLostSince =0;  // since when the target of the monster is out of its senses range (0 = it is not)
    struct EffectHit {
      uint64_t at     = 0;
      Npc*     src    = nullptr;
      int32_t  damage = 0;
      int32_t  type   = 0;
      };
    std::vector<EffectHit>         effectHits;         // the damage of the effects of the scripts (Wld_PlayEffect), it lands when the effect arrives
    uint64_t                       looseWeaponSince=0; // since when the character walks about with a weapon in hand and nothing to fight (0 = it does not)
    AiOuputPipe*                   outputPipe     =nullptr;

    Tempest::Vec3                  moveMobCacheKey={};
    Interactive*                   moveMob        =nullptr;

    GoTo                           go2;
    const WayPoint*                currentFp      =nullptr;
    FpLock                         currentFpLock;
    FpLock                         goToFpLock; // the free point at the end of the way
    WayPath                        wayPath;

    MoveAlgo                       mvAlgo;
    FightAlgo                      fghAlgo;
    uint64_t                       lastEventTime=0;

    uint32_t                       npcUid   = 0;
    uint32_t                       rangedProjectiles = 0;
    bool                           puppet   = false;
    bool                           remotePlayer = false;
    bool                           puppetApply = false;
    bool                           puppetInteract = false;
    bool                           puppetFinish = false;
    bool                           puppetRemoteAnim = false;
    int32_t                        puppetDamage = 0;
    Tempest::Vec3                  puppetPrev = {};
    float                          puppetSpeed = 0;

    float                          angleY   = 0.f;
    float                          runAng   = 0.f;
    float                          moveYawDeg = 0.f;

    Sound                          sfxWeapon;

  friend class MoveAlgo;
  };
