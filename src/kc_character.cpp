// KastCity Module: kc_character.cpp
#include "kastcity.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <atomic>

// === KastCity Unit: metaped ===
namespace metaped {
namespace {
struct Named { uint32_t hash; const char* name; };
// piece on; _0xD91AA37E72B91618 (Ped, item) takes an item off.
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull, kTakeOffNative = 0xD91AA37E72B91618ull;
// Clothing that covers the body: only taken off a ped that has both base layers under it.
const Named kCovering[] = {
    {0x768BC00Au, "undies"}, {0x3E3E663Eu, "altundies"}, {0xC78A7E1Bu, "proxyundies"}, {0xA997270Cu, "bras"}, {0x05028601u, "altbras"}, {0xF8B760F6u, "proxybras"}, {0xB26E035Du, "lingerie"}, {0x156C4292u, "altlingerie"}, {0x8BE5B104u, "proxylingerie"}, {0x1FA32872u, "swimsuit"}, {0x12E116B2u, "altswimsuit"}, {0xDBF778A1u, "proxyswimsuit"},
    {0x1B3E549Cu, "shirts"}, {0xD0C4E8D3u, "altshirts"}, {0xC4F25EB5u, "proxyshirts"}, {0xB7174333u, "tshirts"},
    {0x2530336Du, "alttshirts"}, {0x1D36A415u, "proxytshirts"}, {0x3F50F104u, "tanktops"},
    {0xCDC8E407u, "alttanktops"}, {0xC18815D6u, "proxytanktops"}, {0x690FFEE0u, "sweatshirts"},
    {0x2CAA4535u, "altsweatshirts"}, {0x332E92D8u, "proxysweatshirts"}, {0x70D4BE6Au, "hoodies"},
    {0x0818A780u, "althoodies"}, {0x7C3C43E7u, "proxyhoodies"}, {0xB82D0DBAu, "jackets"}, {0xAD664D61u, "altjackets"},
    {0x53D302D9u, "proxyjackets"}, {0xE06D30CEu, "coats"}, {0xECE2D351u, "altcoats"}, {0x9DEBFCC2u, "proxycoats"},
    {0x485EE834u, "vests"}, {0x52B16A2Eu, "altvests"}, {0x995B4F19u, "proxyvests"}, {0xAC641C9Au, "gilets"},
    {0x69BE105Fu, "altgilets"}, {0x58FED40Cu, "proxygilets"}, {0xE067789Fu, "dress"}, {0xF6DA9DB6u, "altdress"},
    {0x98647411u, "proxydress"}, {0x596DBAB8u, "costume"}, {0xF6D4976Du, "cycling"}, {0x1D4C528Au, "pants"},
    {0xC9A23663u, "altpants"}, {0xAED56539u, "proxypants"}, {0x917311A8u, "shorts"}, {0x49C12CE0u, "altshorts"},
    {0xF5D208E9u, "proxyshorts"}, {0xA0E3AB7Fu, "skirts"}, {0xDAB87ACEu, "altskirts"}, {0xFC364CF7u, "proxyskirts"},
    {0xD7C6BADDu, "shoes"}, {0xC694E875u, "altshoes"}, {0xF861E7CAu, "proxyshoes"}, {0x777EC6EFu, "boots"},
    {0x2393DFC8u, "altboots"}, {0xABDEF141u, "proxyboots"}, {0x7B420F92u, "socks"}, {0x0F8C1911u, "altsocks"},
    {0x6034E61Eu, "proxysocks"}, {0xEABE0032u, "gloves"}, {0xBF41715Du, "altgloves"}, {0x8947A41Cu, "proxygloves"},
    {0xF8BB65BEu, "armortorso"}, {0xD61925EEu, "altarmortorso"}, {0x67C09EC8u, "proxyarmortorso"},
    {0x23858DCEu, "armorarm"}, {0xDF42DDF8u, "altarmorarm"}, {0x12805080u, "proxyarmorarm"},
    {0x8E88BCDEu, "armorleg"}, {0xF31023B4u, "altarmorleg"}, {0xD8814344u, "proxyarmorleg"},
};
// Accessories: on and over the clothes (hats, glasses, jewellery, bags, holsters...); safe on any ped.
const Named kAccessories[] = {
    {0x9925C067u, "hats"}, {0x1D79B81Cu, "althats"}, {0xF9C3EB12u, "proxyhats"}, {0x119F1244u, "helmets"},
    {0xFC12C26Eu, "althelmets"}, {0x6AA98185u, "proxyhelmets"}, {0x7505EF42u, "masks"}, {0xAD29236Eu, "altmasks"},
    {0xD06BD5B2u, "proxymasks"}, {0xD49A5421u, "shades"}, {0xBE054C73u, "altshades"}, {0x1C1DD8CEu, "proxyshades"},
    {0x7A4CDFC3u, "goggles"}, {0xBD36AE49u, "altgoggles"}, {0x3599A872u, "proxygoggles"}, {0xBCC9A791u, "headphones"},
    {0xC721C2ABu, "altheadphones"}, {0x29972BF5u, "proxyheadphones"}, {0xCDD4AEB5u, "haircaps"},
    {0x1B59D99Eu, "althaircaps"}, {0x589AD0AEu, "proxyhaircaps"}, {0x83258230u, "hairaccessories"},
    {0x515C25F5u, "althairaccessories"}, {0xD252B18Fu, "proxyhairaccessories"}, {0xB8F8D0AEu, "bandanas"},
    {0x2406AF37u, "altbandanas"}, {0x5519B61Au, "proxybandanas"}, {0x5FC29285u, "neckwear"},
    {0xFE75E818u, "altneckwear"}, {0xE55253E8u, "proxyneckwear"}, {0x284F1925u, "necklaces"},
    {0xC9789984u, "altnecklaces"}, {0x357638EAu, "proxynecklaces"}, {0x7939AA29u, "rings"}, {0x804BC50Du, "altrings"},
    {0x7B434C9Au, "proxyrings"}, {0xE42FA6F7u, "bracelets"}, {0x7FE84E9Eu, "watches"}, {0xFA35111Fu, "altwatches"},
    {0x5B72184Au, "proxywatches"}, {0x1B2AE76Cu, "piercings"}, {0x0F334493u, "altpiercings"},
    {0x4835F342u, "proxypiercings"}, {0x3F7F3587u, "badges"}, {0x35BC0933u, "altbadges"},
    {0x3ABFC3EEu, "proxybadges"}, {0xF833735Au, "pins"}, {0xF463F569u, "altpins"}, {0x3620668Eu, "proxypins"},
    {0x5374A87Eu, "patches"}, {0x98C1C4CEu, "altpatches"}, {0xAE0CADF3u, "proxypatches"},
    {0x2BBA24D3u, "beltbuckles"}, {0x71C2EC23u, "altbeltbuckles"}, {0x041E206Du, "proxybeltbuckles"},
    {0x877A2CF7u, "suspenders"}, {0x81332D8Cu, "altsuspenders"}, {0x507C807Du, "proxysuspenders"},
    {0x76F0E272u, "aprons"}, {0x35C97FE3u, "altaprons"}, {0x1D59E7C9u, "proxyaprons"},
    {0x9BD332FBu, "holstersshoulder"}, {0x2BEF17A5u, "altholstersshoulder"}, {0x3EFBF17Au, "proxyholstersshoulder"},
    {0xE193801Eu, "holstersleg"}, {0xF6C29CF8u, "altholstersleg"}, {0x423D8367u, "proxyholstersleg"},
    {0xECA1A362u, "holstersarm"}, {0x95C392B3u, "altholstersarm"}, {0x813B3D06u, "proxyholstersarm"},
    {0xA0D27180u, "backpacks"}, {0x874E227Fu, "altbackpacks"}, {0x1C25FCFFu, "proxybackpacks"},
    {0x8D150D40u, "handbags"}, {0xB699A081u, "althandbags"}, {0x5FA93914u, "proxyhandbags"},
    {0xB57E3AA1u, "dufflebags"}, {0x9B20585Au, "altdufflebags"}, {0x6A3525F3u, "proxydufflebags"},
    {0xBC87A0F7u, "slings"}, {0xF8F6EA7Du, "altslings"}, {0xB6AA477Fu, "proxyslings"}, {0x36F78B53u, "bagstraps"},
    {0x198C9A6Eu, "altbagstraps"}, {0xBB96160Du, "proxybagstraps"}, {0x1ED4D745u, "parachutes"},
    {0x75060BEDu, "altparachutes"}, {0x9899D996u, "proxyparachutes"}, {0xA478703Eu, "lights"},
    {0x6D7004FEu, "altlights"}, {0x3E433B5Fu, "proxylights"}, {0xEF9F3DC2u, "wings"}, {0x46B0D46Fu, "altwings"},
    {0x25EDE02Au, "proxywings"}, {0xBF718B3Au, "wraps"}, {0xD2F55047u, "altwraps"}, {0x398A31B5u, "proxywraps"},
};
// The body: two layers under the clothes. Jason, Lucia and the ambient peds have basetops / basebottoms; the story and
// left Mandy dressed as "no body under its clothes"; her categories are in no category table, the names were found by
// hashing candidates).
constexpr uint32_t kBaseTops = 0x34596CE1u, kBaseBottoms = 0x4E347DC1u;        // joaat("basetops"), joaat("basebottoms")
constexpr uint32_t kBodyUppers = 0x3817131Du, kBodyLowers = 0x44925BFDu;       // joaat("bodyuppers"), joaat("bodylowers")
// The person: never listed in Wearing Now, never taken off, never counted as clothes. Taking one off a ped leaves a hole
// where that part of the body was (in game, 2026-12-08: Mandy's skin parts were listed and came off).
const Named kBody[] = {
    {kBaseTops, "basetops"}, {kBaseBottoms, "basebottoms"}, {0xB094E700u, "altbasetops"}, {0x6EDE472Eu, "altbasebottoms"},
    {0x05DCC7A8u, "proxybasetops"}, {0x121D2B2Bu, "proxybasebottoms"},
    {kBodyUppers, "bodyuppers"}, {kBodyLowers, "bodylowers"}, {0xCFDFF07Du, "altbodyuppers"}, {0x4B894C48u, "altbodylowers"},
    {0x71D870ADu, "proxybodyuppers"}, {0xA684DF51u, "proxybodylowers"},
    {0xAC82AD6Bu, "fullbody"}, {0x20AAFA4Du, "altfullbody"}, {0x5E03C64Bu, "proxyfullbody"},
    {0x378AD10Cu, "heads"}, {0xC43CD230u, "altheads"}, {0x61326BC9u, "proxyheads"},
    {0xEA24B45Eu, "eyes"}, {0x87BBF6B1u, "alteyes"}, {0x53A7715Fu, "proxyeyes"},
    {0x96EDAE5Cu, "teeth"}, {0x5CA211D2u, "altteeth"}, {0xC348277Eu, "proxyteeth"},
    {0xDE72533Bu, "eyelashes"}, {0x9FA9B61Du, "alteyelashes"}, {0xDD786BF7u, "proxyeyelashes"},
    {0xF87BA513u, "eyecaps"}, {0xEE602204u, "alteyecaps"}, {0x123AA1ABu, "proxyeyecaps"},
    {0xB7F3ECA1u, "fingernails"}, {0xC97C0C01u, "altfingernails"}, {0x2F8556CDu, "proxyfingernails"},
    {0x38B84C7Du, "hairstrands"}, {0xCDECC238u, "althairstrands"}, {0x3C31D8BFu, "proxyhairstrands"},
    // a story model's own colouring and make-up (cs_mandy): part of the person, not pieces to take off
    {0x2B7F9BC8u, "skintone"}, {0x7C50AD43u, "brows"}, {0xBC5D1108u, "browscolor"}, {0x83A664E7u, "lashes"},
    {0xBB5A1E47u, "lashescolor"}, {0x83BC550Au, "haircolor"}, {0x9F7CE58Fu, "makeuplipstick"}, {0x8CBFFD53u, "makeupeyeshadow"},
    {0x424F80A0u, "makeupeyeliner"},
};
// Hair and beards: listed in Wearing Now (a catalog hairstyle replaces them), never taken off by Take Off Everything.
const Named kHair[] = {
    {0x864B03AEu, "hair"}, {0x7C3689DCu, "althair"}, {0xDCEE8C18u, "proxyhair"},
    {0x44D2709Fu, "beard"}, {0xB84DB493u, "altbeard"}, {0x85DC8364u, "proxybeard"},
};

const Named* find(const Named* b, const Named* e, uint32_t h) {
    for (const Named* p = b; p != e; ++p) if (p->hash == h) return p;
    return nullptr;
}
bool covering(uint32_t h) { return find(std::begin(kCovering), std::end(kCovering), h) != nullptr; }
bool accessory(uint32_t h) { return find(std::begin(kAccessories), std::end(kAccessories), h) != nullptr; }
bool has(const std::vector<uint32_t>& v, uint32_t h) { return std::find(v.begin(), v.end(), h) != v.end(); }
}  // namespace

std::string name(uint32_t h) {
    if (const Named* n = find(std::begin(kCovering), std::end(kCovering), h)) return n->name;
    if (const Named* n = find(std::begin(kAccessories), std::end(kAccessories), h)) return n->name;
    if (const Named* n = find(std::begin(kBody), std::end(kBody), h)) return n->name;
    if (const Named* n = find(std::begin(kHair), std::end(kHair), h)) return n->name;
    return util::fmt("%08X", h);
}

#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kResolveRva = 0x0526E340, kMetaRva = 0x00FE83B0, kRemoveRva = 0x027AB720;
// Dressing a ped from its inventory, the way the game does it at 0x0384FA70 (it dresses peds there; the wardrobe is
// read by 0x02772770):
//   0x01AD8D40 (u32* inv out, u8* created out, u8 type 2)       a look inventory
//   0x01AD8A60 (CPed*, u32 inv) -> bool                         tied to the ped
//   0x02772770 (u32 inv, CPed*, const u32 ref[2] or null, 0, 0, 0)  filled; no item: from the ped's own inventory
//                                                                and its wardrobe (what is worn)
//   0x027993D0 (u32 inv, u8 1, Delegate* built, Delegate* failed)  built asynchronously; when built the game's own
//                                                                0x0384FD20 puts it on the ped (0x027782F0) and frees it
// A Delegate is { ctx, invoke(ctx), copy(dst, src), destroy }: the game copies ctx with copy, so the stack is fine.
// 0x0384FA70's: built = { {u32 pedHandle, u32 inv, u8 flag, u32 ref[2]}, 0x0384FD20, 0x02FA9450, 0x00004380 },
// failed = { {u32 inv}, 0x02799220 (frees the inventory), 0x013B41F0, 0x00004380 }. pedHandle is the ped's slot in
// the ped pool (*0x0ABB6918: base, element size, flags at +0x28), as 0x0384FA70 works it out.
constexpr uint64_t kNewInvRva = 0x01AD8D40, kAttachRva = 0x01AD8A60, kFillRva = 0x02772770, kBuildRva = 0x027993D0,
                   kBuiltRva = 0x0384FD20, kCopy20Rva = 0x02FA9450, kFailedRva = 0x02799220, kCopy4Rva = 0x013B41F0,
                   kNopRva = 0x00004380, kPedPoolRva = 0x0ABB6918;
const uint8_t kNewInvSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE};
const uint8_t kAttachSig[] = {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00};
const uint8_t kFillSig[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA8};
const uint8_t kBuildSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE};
const uint8_t kBuiltSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B, 0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01, 0x00,
                             0x0F, 0x84, 0xDA, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x15, 0xDB, 0x6B, 0x36, 0x07};
const uint8_t kCopy20Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01};
const uint8_t kFailedSig[] = {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF};
const uint8_t kCopy4Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3};
const uint8_t kNopSig[] = {0xC3};
// The first bytes of each routine in 1.0.2.1 (a moved or patched routine is never called).
const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
constexpr uint64_t kKeyRva = 0x01A67930, kResidentRva = 0x019E4DD0, kRequestRva = 0x007A0E80;
constexpr uint32_t kModelInfoOff = 0x20, kGenderOff = 0x264, kGenderOther = 0xF6A70676u;
constexpr uint64_t kRemoveItemRva = 0x019E50C0;  // RemoveMetaPedItem(u32 ecs handle, u32 item, u32 hide proxy 0)
const uint8_t kRemoveItemSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC3, 0x89, 0xD6, 0x89, 0xCD, 0xE8};
constexpr uint32_t kItemOff = 0x50, kRecordOff = 0x08, kRecordScan = 0x20;
const uint8_t kKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44, 0x89, 0xC5,
                           0x89, 0x11, 0x44, 0x89, 0x49, 0x04, 0x66, 0xC7, 0x41, 0x09};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20,
                                0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0xE8};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00,
                               0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00};
const uint8_t kMetaSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};
const uint8_t kRemoveSig[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9,
                              0x74, 0x48, 0x83, 0x7A, 0x08, 0x00, 0x48, 0x89, 0xD7, 0x74, 0x3F, 0x8B, 0xA9, 0x9C, 0x00, 0x00, 0x00};
constexpr uint32_t kEcsOff = 0x9C, kCountOff = 0x160, kBlocksOff = 0x168, kEntrySize = 0x28, kCatOff = 0x54;
constexpr uint32_t kMaxComponents = 512;
constexpr uint8_t kFlags = 0x1D;

struct Slice { const uint32_t* categories; uint32_t count; uint32_t reserved; };
static_assert(sizeof(Slice) == 16, "MetaPed category slice layout");
using ResolveFn = uint64_t(__fastcall*)(const void*);
using MetaFn = uint64_t(__fastcall*)(uint32_t);
using RemoveFn = void(__fastcall*)(uint64_t, const Slice*, void*, uint8_t);
struct Delegate { const void* ctx; uint64_t invoke, copy, destroy; };
static_assert(sizeof(Delegate) == 32, "the game copies a delegate as 32 bytes");
#pragma pack(push, 4)
struct BuiltCtx { uint32_t pedHandle, inv; uint8_t flag, pad[3]; uint32_t ref[2]; };
#pragma pack(pop)
static_assert(sizeof(BuiltCtx) == 0x14, "0x0384FA70's context: 0x02FA9450 copies 0x14 bytes");
using NewInvFn = uint64_t(__fastcall*)(uint32_t*, uint8_t*, uint8_t);
using AttachFn = uint8_t(__fastcall*)(uint64_t, uint32_t);
using FillFn = uint64_t(__fastcall*)(uint32_t, uint64_t, const uint32_t*, uint64_t, uint64_t, uint32_t);
using BuildFn = uint8_t(__fastcall*)(uint32_t, uint8_t, const Delegate*, const Delegate*);
using KeyFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t, uint32_t);
using ResidentFn = uint8_t(__fastcall*)(const uint8_t*);
using RequestFn = void*(__fastcall*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);
using RemoveItemFn = void(__fastcall*)(uint32_t, uint32_t, uint32_t);

uint64_t g_base = 0;
int g_state = 0;        // 0 unchecked, 1 ready, -1 not this build
bool g_faulted = false; // a fault switches it off for the session
std::string g_why;

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
// of a lead's pieces asked it four times a piece: several hundred calls, twice a second while Wear Their Look's guard ran.
// VirtualQuery answers for a whole region of pages with the same state, so one answer covers every later address in it.
// A plain struct, so the guarded routines below can hold one.
//
// the dozens a read still made cost 4-10 ms, once a second while Wear Their Look's guard watched a lead. The game's
// pieces live in the same few heap regions read after read, so they're asked about once. Memory that changes after
// that is still safe: the reads are guarded, a fault (or a page found unreadable) forgets every region known, and the
// next read asks again. What VirtualQuery is there to keep away (a guard page, as on a thread's stack) isn't in a heap.
struct Regions {
    uint64_t lo[48], hi[48];
    int n;
};
bool readableIn(Regions& r, uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        bool known = false;
        for (int i = 0; i < r.n && !known; ++i) known = q >= r.lo[i] && q < r.hi[i];
        if (known) continue;
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
        const uint64_t lo = reinterpret_cast<uint64_t>(mi.BaseAddress), hi = lo + mi.RegionSize;
        const int slot = r.n < 48 ? r.n++ : int((q >> 12) % 48);  // full: one of them makes room
        r.lo[slot] = lo;
        r.hi[slot] = hi;
    }
    return true;
}
bool same(uint64_t rva, const uint8_t* sig, size_t n) { return readable(g_base + rva, n) && memcmp(reinterpret_cast<const void*>(g_base + rva), sig, n) == 0; }
// (Vodka 4.3, issue report) shows where the signature moved instead of only "failed".
bool sameLogged(const char* name, uint64_t rva, const uint8_t* sig, size_t n) {
    if (same(rva, sig, n)) return true;
    char want[64] = {}, got[64] = {};
    for (size_t i = 0; i < n && i < 16; ++i) snprintf(want + i * 3, 4, "%02X ", sig[i]);
    if (readable(g_base + rva, n))
        for (size_t i = 0; i < n && i < 16; ++i) snprintf(got + i * 3, 4, "%02X ", reinterpret_cast<const uint8_t*>(g_base + rva)[i]);
    else snprintf(got, sizeof got, "unreadable");
    util::log("metaped: %s at game+0x%llX: expected %s, found %s", name, (unsigned long long)rva, want, got);
    return false;
}

// 10 bytes, ViceHook.log of the Vodka report). The game's own callers go through that detour too, and calling it from
// here does the same; the rest of the routine is still the build's, so it's checked from `prefix` on.
bool sameOrDetoured(const char* name, uint64_t rva, const uint8_t* sig, size_t n, size_t prefix) {
    if (same(rva, sig, n)) return true;
    if (prefix >= 5 && prefix < n && readable(g_base + rva, n)) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(g_base + rva);
        bool nops = true;
        for (size_t i = 5; i < prefix; ++i) nops = nops && p[i] == 0x90;
        if (p[0] == 0xE9 && nops && memcmp(p + prefix, sig + prefix, n - prefix) == 0) {
            util::log("metaped: %s at game+0x%llX is detoured by the layer (jmp + nops over its first %u bytes); the rest matches, accepted",
                      name, (unsigned long long)rva, (unsigned)prefix);
            return true;
        }
    }
    return sameLogged(name, rva, sig, n);
}

bool check() {
    if (g_faulted) { g_why = "switched off after a fault this session (ViceHook.log)"; return false; }
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !readable(g_base, 0x400)) { g_why = "game image not found"; return false; }
    memcpy(&pe, reinterpret_cast<const void*>(g_base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60)) { g_why = "game image unreadable"; return false; }
    memcpy(&stamp, reinterpret_cast<const void*>(g_base + pe + 8), 4);
    memcpy(&size, reinterpret_cast<const void*>(g_base + pe + 0x18 + 0x38), 4);
    if (stamp != KASTCITY_GAME_BUILD || size < kImageSize) { g_why = "needs game build 1.0.2.1"; return false; }
    const bool okResolve = sameLogged("resolve", kResolveRva, kResolveSig, sizeof kResolveSig);
    const bool okMeta = sameLogged("meta", kMetaRva, kMetaSig, sizeof kMetaSig);
    const bool okRemove = sameOrDetoured("remove", kRemoveRva, kRemoveSig, sizeof kRemoveSig, 10);
    if (!okResolve || !okMeta || !okRemove) {
        g_why = "the game's MetaPed routines aren't where 1.0.2.1 has them";
        util::log("metaped: signature check failed, switched off");
        return false;
    }
    g_state = 1;
    return true;
}

uint64_t guardedResolve(uint64_t a, uint64_t b) {
    alignas(16) uint64_t ref[2] = {a, b};
    __try {
        return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(ref);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return 0;
    }
}
uint64_t guardedMeta(uint32_t ecs) {
    __try {
        return reinterpret_cast<MetaFn>(g_base + kMetaRva)(ecs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return 0;
    }
}
// 1 started, 0 the game said no (why in *step), -1 a fault.
// refs: count {item, style} pairs, all put in one look inventory (count 0: the ped's own record of its look).
int guardedDress(uint64_t ped, const uint32_t* refs, uint32_t count, int* step) {
    __try {
        *step = 0;  // the ped's pool handle
        const uint64_t pool = *reinterpret_cast<const uint64_t*>(g_base + kPedPoolRva);
        if (!pool) return 0;
        const uint64_t base = *reinterpret_cast<const uint64_t*>(pool);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 8);
        const uint64_t flags = *reinterpret_cast<const uint64_t*>(pool + 0x28);
        if (!base || !size || !flags || ped < base) return 0;
        const uint32_t idx = uint32_t((ped - base) / size) & 0x1FFFF;
        const uint32_t handle = (*reinterpret_cast<const uint32_t*>(flags + uint64_t(idx) * 4) & 0xFFFE0000u) | idx;
        *step = 1;  // a look inventory
        uint32_t inv = 0xFFFFFFFFu;
        uint8_t created = 0;
        reinterpret_cast<NewInvFn>(g_base + kNewInvRva)(&inv, &created, 2);
        if ((inv & 0xFFFF) == 0xFFFF) return 0;
        *step = 2;  // tied to the ped
        if (!reinterpret_cast<AttachFn>(g_base + kAttachRva)(ped, inv)) return 0;
        *step = 3;  // filled
        if (!count) reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, nullptr, 0, 0, 0);
        for (uint32_t i = 0; i < count; ++i) reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, refs + 2 * i, 0, 0, 0);
        *step = 4;  // built, then put on by the game's own completion
        BuiltCtx built{handle, inv, 0, {0, 0}, {0u, 0u}};
        const uint32_t failedCtx = inv;
        const Delegate onBuilt{&built, g_base + kBuiltRva, g_base + kCopy20Rva, g_base + kNopRva};
        const Delegate onFailed{&failedCtx, g_base + kFailedRva, g_base + kCopy4Rva, g_base + kNopRva};
        if (!reinterpret_cast<BuildFn>(g_base + kBuildRva)(inv, 1, &onBuilt, &onFailed)) return 0;
        *step = 5;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// cover when it builds a look, not when one piece is added to it or taken off; so after a change to a look the body was
// is the whole look the ped wears, another character's pieces included) and the game's outfit-collection steps
// a collection from _REQUEST_OUTFIT_COLLECTION, the ped copied
// into it (0x01905CE10F8F2159, everything it wears), tied to the ped and built by the same routines as `dress`; the game's
// own completion puts it on the ped and frees the collection. 1 started, 0 the game said no (step), -1 a fault.
int guardedRebuild(uint64_t ped, const Ped* pedRef, int* step) {
    __try {
        *step = 0;
        const uint64_t pool = *reinterpret_cast<const uint64_t*>(g_base + kPedPoolRva);
        if (!pool) return 0;
        const uint64_t base = *reinterpret_cast<const uint64_t*>(pool);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 8);
        const uint64_t flags = *reinterpret_cast<const uint64_t*>(pool + 0x28);
        if (!base || !size || !flags || ped < base) return 0;
        const uint32_t idx = uint32_t((ped - base) / size) & 0x1FFFF;
        const uint32_t handle = (*reinterpret_cast<const uint32_t*>(flags + uint64_t(idx) * 4) & 0xFFFE0000u) | idx;
        *step = 1;  // a collection
        const uint32_t inv = uint32_t(vh::invoke<int>(0xF3C87E2F9F2FF6B1ull));
        if ((inv & 0xFFFF) == 0xFFFF || !inv) return 0;
        *step = 2;  // the ped copied into it
        if (!vh::invoke<BOOL>(0x01905CE10F8F2159ull, *pedRef, int(inv))) {
            vh::invoke<void>(0x8D7FC24751107432ull, int(inv));
            return 0;
        }
        *step = 3;  // tied to the ped
        if (!reinterpret_cast<AttachFn>(g_base + kAttachRva)(ped, inv)) {
            vh::invoke<void>(0x8D7FC24751107432ull, int(inv));
            return 0;
        }
        *step = 4;  // built, then put on by the game's own completion
        BuiltCtx built{handle, inv, 0, {0, 0}, {0u, 0u}};
        const uint32_t failedCtx = inv;
        const Delegate onBuilt{&built, g_base + kBuiltRva, g_base + kCopy20Rva, g_base + kNopRva};
        const Delegate onFailed{&failedCtx, g_base + kFailedRva, g_base + kCopy4Rva, g_base + kNopRva};
        if (!reinterpret_cast<BuildFn>(g_base + kBuildRva)(inv, 1, &onBuilt, &onFailed)) return 0;
        *step = 5;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
bool guardedRemove(uint64_t ped, const Slice* s) {
    __try {
        reinterpret_cast<RemoveFn>(g_base + kRemoveRva)(ped, s, nullptr, kFlags);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return false;
    }
}
Regions g_known{};  // the regions the reads below found readable, until one fails
int forget() {
    g_known.n = 0;
    return -1;
}
// The component categories, into out (at most kMaxComponents), and each component's definition into defs when given
// (a different piece in the same category has a different definition). -1 on a fault.
int guardedList(uint64_t meta, uint32_t* out, uint64_t* defs) {
    Regions& seen = g_known;
    __try {
        if (!readableIn(seen, meta + kCountOff, 8)) return forget();
        const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
        if (count > kMaxComponents) return forget();
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
            if (!readableIn(seen, blockAt, 8)) return forget();
            const uint64_t block = *reinterpret_cast<const uint64_t*>(blockAt);
            const uint64_t entry = block + uint64_t(i % 3) * kEntrySize;
            if (!readableIn(seen, entry, 8)) return forget();
            const uint64_t def = *reinterpret_cast<const uint64_t*>(entry);
            if (!readableIn(seen, def + kCatOff, 4)) return forget();
            out[i] = *reinterpret_cast<const uint32_t*>(def + kCatOff);
            if (defs) defs[i] = def;
        }
        return int(count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return forget();
    }
}

// Every component: category, item, definition, and the piece's key when its record holds a valid one. -1 on a fault.
int guardedWorn(uint64_t meta, Worn* out, uint32_t max) {
    Regions& seen = g_known;
    __try {
        if (!readableIn(seen, meta + kCountOff, 8)) return forget();
        const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
        if (count > kMaxComponents || count > max) return forget();
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
            if (!readableIn(seen, blockAt, 8)) return forget();
            const uint64_t entry = *reinterpret_cast<const uint64_t*>(blockAt) + uint64_t(i % 3) * kEntrySize;
            if (!readableIn(seen, entry, 16)) return forget();
            const uint64_t def = *reinterpret_cast<const uint64_t*>(entry);
            if (!readableIn(seen, def + kItemOff, 8)) return forget();
            Worn& w = out[i];
            w = Worn{};
            w.def = def;
            w.item = *reinterpret_cast<const uint32_t*>(def + kItemOff);
            w.cat = *reinterpret_cast<const uint32_t*>(def + kCatOff);
            const uint64_t rec = *reinterpret_cast<const uint64_t*>(entry + kRecordOff);
            if (!w.item || !readableIn(seen, rec, kRecordScan + 12)) continue;
            for (uint32_t o = 0; o <= kRecordScan; o += 4) {  // the key, checked: its item, and the 0xFF that ends every key
                const uint8_t* k = reinterpret_cast<const uint8_t*>(rec + o);
                uint32_t item = 0;
                memcpy(&item, k, 4);
                if (item != w.item || k[11] != 0xFF) continue;
                memcpy(&w.key.lo, k, 8);
                memcpy(&w.key.hi, k + 8, 4);
                w.key.gender = k[8] >> 4;
                w.keyAt = int(o);
                break;
            }
        }
        return int(count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return forget();
    }
}
int guardedRaw(uint64_t meta, RawPiece* out, uint32_t max) {
    Regions& seen = g_known;
    __try {
        if (!readableIn(seen, meta + kCountOff, 8)) return forget();
        const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
        if (count > kMaxComponents || count > max) return forget();
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
            if (!readableIn(seen, blockAt, 8)) return forget();
            const uint64_t entry = *reinterpret_cast<const uint64_t*>(blockAt) + uint64_t(i % 3) * kEntrySize;
            if (!readableIn(seen, entry, kEntrySize)) return forget();
            RawPiece& r = out[i];
            r = RawPiece{};
            memcpy(r.entry, reinterpret_cast<const void*>(entry), sizeof r.entry);
            r.def = *reinterpret_cast<const uint64_t*>(entry);
            r.rec = *reinterpret_cast<const uint64_t*>(entry + kRecordOff);
            if (readableIn(seen, r.def, sizeof r.definition)) {
                memcpy(r.definition, reinterpret_cast<const void*>(r.def), sizeof r.definition);
                r.item = *reinterpret_cast<const uint32_t*>(r.def + kItemOff);
                r.cat = *reinterpret_cast<const uint32_t*>(r.def + kCatOff);
                r.haveDef = true;
            }
            if (readableIn(seen, r.rec, sizeof r.record)) {
                memcpy(r.record, reinterpret_cast<const void*>(r.rec), sizeof r.record);
                r.haveRecord = true;
            }
        }
        return int(count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return forget();
    }
}
bool guardedRemoveItem(uint32_t ecs, uint32_t item) {
    __try {
        reinterpret_cast<RemoveItemFn>(g_base + kRemoveItemRva)(ecs, item, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return false;
    }
}

// The key builder alone (no ped): 1 ran, -1 a fault. An item with no version for that gender comes back zeroed.
int guardedBuild(uint32_t item, uint32_t gender, uint8_t* key) {
    __try {
        reinterpret_cast<KeyFn>(g_base + kKeyRva)(key, item, gender, 0);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// The gender value the game builds this ped's item keys with (as 0x02F800E0 works it out): 1 read, 0 no field, -1 fault.
int guardedGender(uint64_t ped, uint32_t* gender) {
    __try {
        if (!readable(ped + kModelInfoOff, 8)) return 0;
        const uint64_t mi = *reinterpret_cast<const uint64_t*>(ped + kModelInfoOff);
        if (!readable(mi + kGenderOff, 4)) return 0;
        const uint32_t h = *reinterpret_cast<const uint32_t*>(mi + kGenderOff);
        *gender = h != 0 && h != kGenderOther ? 1u : 0u;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// The game's item key for this ped's body: 1 built, 0 the model has no gender field, -1 a fault.
int guardedKey(uint64_t ped, uint32_t item, uint32_t pack, uint8_t* key, uint32_t* gender) {
    __try {
        if (!readable(ped + kModelInfoOff, 8)) return 0;
        const uint64_t mi = *reinterpret_cast<const uint64_t*>(ped + kModelInfoOff);
        if (!readable(mi + kGenderOff, 4)) return 0;
        const uint32_t h = *reinterpret_cast<const uint32_t*>(mi + kGenderOff);
        *gender = h != 0 && h != kGenderOther ? 1u : 0u;
        reinterpret_cast<KeyFn>(g_base + kKeyRva)(key, item, *gender, pack);
        key[10] = 0x0F;  // every LOD (0x02F800E0 does the same)
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
int guardedResident(const uint8_t* key) {
    __try {
        return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// 1 the game took the request, 0 it didn't (its invalid key came back), -1 a fault.
int guardedRequest(const uint8_t* key) {
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};  // the game reads it with an aligned load (nvianin: vmovaps at 0x00B46DFC)
    alignas(16) Delegate none[2] = {};
    __try {
        reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key, 0, pos, &none[0], &none[1]);
        return memcmp(out, key, 12) == 0 ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}

// The ped's object and its MetaPed object, looked up again every time (a ped can be rebuilt or deleted).
bool objects(const Ped& p, uint64_t* ped, uint64_t* meta, std::string* why) {
    *ped = *meta = 0;
    if (!check()) { if (why) *why = g_why; return false; }
    if (!game::exists(p)) { if (why) *why = "no ped"; return false; }
    *ped = guardedResolve(p.a, p.b);
    uint32_t ecs = 0;
    if (*ped && readable(*ped + kEcsOff, 4)) memcpy(&ecs, reinterpret_cast<const void*>(*ped + kEcsOff), 4);
    if (ecs) *meta = guardedMeta(ecs);
    if (!*ped || !*meta) { if (why) *why = g_faulted ? "fault reading the ped (switched off)" : "this ped has no MetaPed look"; return false; }
    return true;
}
}  // namespace

bool supported(std::string* why) {
    const bool ok = check();
    if (!ok && why) *why = g_why;
    return ok;
}

// The ped's object (CPed*) from its reference, through the same checked, guarded resolver (Body Shape uses it).
uint64_t pedObject(const Ped& p) {
    if (!check() || !game::exists(p)) return 0;
    return guardedResolve(p.a, p.b);
}

bool read(const Ped& p, std::vector<uint32_t>* out, std::string* why) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    uint32_t buf[kMaxComponents];
    const int n = guardedList(meta, buf, nullptr);
    if (n < 0) { if (why) *why = "its component list is unreadable"; return false; }
    out->assign(buf, buf + n);
    return true;
}

bool canDress(std::string* why) {
    if (!check()) { if (why) *why = g_why; return false; }
    static int ok = 0;  // the routines' first bytes, checked once
    if (!ok)
        ok = same(kNewInvRva, kNewInvSig, sizeof kNewInvSig) && same(kAttachRva, kAttachSig, sizeof kAttachSig) &&
                     same(kFillRva, kFillSig, sizeof kFillSig) && same(kBuildRva, kBuildSig, sizeof kBuildSig) &&
                     same(kBuiltRva, kBuiltSig, sizeof kBuiltSig) && same(kCopy20Rva, kCopy20Sig, sizeof kCopy20Sig) &&
                     same(kFailedRva, kFailedSig, sizeof kFailedSig) && same(kCopy4Rva, kCopy4Sig, sizeof kCopy4Sig) &&
                     same(kNopRva, kNopSig, sizeof kNopSig) && readable(g_base + kPedPoolRva, 8)
                 ? 1 : -1;
    if (ok < 0) {
        if (why) *why = "the game's dressing routines aren't where 1.0.2.1 has them";
        return false;
    }
    return true;
}

bool dress(const Ped& p, const std::vector<uint32_t>& items, std::string* why) {
    if (!canDress(why)) return false;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    std::vector<uint32_t> refs;  // {item, style 0: the item's own}
    for (uint32_t it : items) refs.insert(refs.end(), {it, 0u});
    int step = 0;
    const int r = guardedDress(ped, refs.data(), uint32_t(items.size()), &step);
    static const char* const kStep[] = {"no ped slot", "no look inventory", "the look inventory wasn't tied to the ped",
                                        "fill", "the game didn't start the build", "started"};
    if (r < 0) {
        if (why) *why = std::string("the game's dressing faulted at ") + kStep[step] + " (switched off for this session)";
        util::log("metaped: dress faulted at step %d; switched off", step);
        return false;
    }
    if (r == 0) {
        if (why) *why = kStep[step];
        return false;
    }
    return true;
}

bool rebuild(const Ped& p, std::string* why) {
    if (!canDress(why)) return false;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    int step = 0;
    const int r = guardedRebuild(ped, &p, &step);
    static const char* const kStep[] = {"no ped slot", "no collection", "the game wouldn't copy the ped", "the collection wasn't tied to the ped",
                                        "the game didn't start the build", "started"};
    if (r < 0) {
        if (why) *why = std::string("the game's rebuild faulted at ") + kStep[step] + " (switched off for this session)";
        util::log("metaped: rebuild faulted at step %d; switched off", step);
        return false;
    }
    if (r == 0) {
        if (why) *why = kStep[step];
        util::log("metaped: rebuild: %s", kStep[step]);
        return false;
    }
    return true;
}

bool look(const Ped& p, std::vector<Component>* out, std::string* why) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    std::vector<uint32_t> cats(kMaxComponents);  // on the heap: the fibers' stacks are small
    std::vector<uint64_t> defs(kMaxComponents);
    const int n = guardedList(meta, cats.data(), defs.data());
    if (n < 0) { if (why) *why = "its component list is unreadable"; return false; }
    for (int i = 0; i < n; ++i) out->push_back({cats[i], defs[i]});
    return true;
}

bool remove(const Ped& p, const std::vector<uint32_t>& categories, std::string* why) {
    if (categories.empty()) return true;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    const Slice s{categories.data(), uint32_t(categories.size()), 0};
    if (!guardedRemove(ped, &s)) {
        if (why) *why = "the game's removal faulted (switched off for this session)";
        util::log("metaped: removal faulted on %u categories; switched off", s.count);
        return false;
    }
    return true;
}

bool canWear(std::string* why) {
    if (!check()) { if (why) *why = g_why; return false; }
    static int ok = 0;
    if (!ok)
        ok = same(kKeyRva, kKeySig, sizeof kKeySig) && same(kResidentRva, kResidentSig, sizeof kResidentSig) &&
                     same(kRequestRva, kRequestSig, sizeof kRequestSig) && same(kRemoveItemRva, kRemoveItemSig, sizeof kRemoveItemSig) &&
                     game::nativeOk(kWearNative) && game::nativeOk(kTakeOffNative)
                 ? 1 : -1;
    if (ok < 0) {
        if (why) *why = "the game's clothing loader isn't where 1.0.2.1 has it";
        return false;
    }
    return true;
}

bool pieceKey(const Ped& p, uint32_t item, PieceKey* out, std::string* why, uint32_t pack) {
    *out = PieceKey{};
    if (!canWear(why)) return false;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    alignas(16) uint8_t key[16] = {};
    uint32_t gender = 0;
    const int r = guardedKey(ped, item, pack, key, &gender);
    if (r < 0) { if (why) *why = "the game's item key faulted (switched off for this session)"; util::log("metaped: item key faulted; switched off"); return false; }
    uint32_t got = 0;
    memcpy(&got, key, 4);
    if (r == 0 || got != item) { if (why) *why = "the game has no such piece for this body"; return false; }
    memcpy(&out->lo, key, 8);
    memcpy(&out->hi, key + 8, 4);
    out->gender = int(gender);
    return true;
}

int pieceLoaded(const PieceKey& k) {
    if (!canWear(nullptr) || !k.lo) return -1;
    alignas(16) uint8_t key[16] = {};
    memcpy(key, &k.lo, 8);
    memcpy(key + 8, &k.hi, 4);
    return guardedResident(key);
}

bool requestPiece(const PieceKey& k, std::string* why) {
    if (!canWear(why)) return false;
    alignas(16) uint8_t key[16] = {};
    memcpy(key, &k.lo, 8);
    memcpy(key + 8, &k.hi, 4);
    const int r = guardedRequest(key);
    if (r < 0) { if (why) *why = "the game's loader faulted (switched off for this session)"; util::log("metaped: request faulted; switched off"); return false; }
    if (!r && why) *why = "the game wouldn't load it";
    return r == 1;
}

bool worn(const Ped& p, std::vector<Worn>* out, std::string* why) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    std::vector<Worn> buf(kMaxComponents);  // on the heap: the fibers' stacks are small
    const int n = guardedWorn(meta, buf.data(), kMaxComponents);
    if (n < 0) { if (why) *why = "its component list is unreadable"; return false; }
    out->assign(buf.begin(), buf.begin() + n);
    return true;
}

bool rawPieces(const Ped& p, std::vector<RawPiece>* out, std::string* why) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    std::vector<RawPiece> buf(kMaxComponents);  // on the heap: the fibers' stacks are small
    const int n = guardedRaw(meta, buf.data(), kMaxComponents);
    if (n < 0) { if (why) *why = "its component list is unreadable"; return false; }
    out->assign(buf.begin(), buf.begin() + n);
    return true;
}

int itemFits(uint32_t item, int gender) {
    if (!canWear(nullptr) || gender < 0 || gender > 1) return -1;
    alignas(16) uint8_t key[16] = {};
    const int r = guardedBuild(item, uint32_t(gender), key);
    if (r < 0) return -1;
    uint32_t got = 0;
    memcpy(&got, key, 4);
    return got == item ? 1 : 0;
}

int bodyGender(const Ped& p) {
    if (!canWear(nullptr)) return -1;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, nullptr)) return -1;
    uint32_t gender = 0;
    return guardedGender(ped, &gender) == 1 ? int(gender) : -1;
}

bool removeItem(const Ped& p, uint32_t item, std::string* why) {
    if (!canWear(why)) return false;
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta, why)) return false;
    uint32_t ecs = 0;
    memcpy(&ecs, reinterpret_cast<const void*>(ped + kEcsOff), 4);
    if (!guardedRemoveItem(ecs, item)) {
        if (why) *why = "the game's piece removal faulted (switched off for this session)";
        util::log("metaped: remove item %08X faulted; switched off", item);
        return false;
    }
    return true;
}

#else  // the simulator, and builds that aren't MSVC: the game's code isn't there
// The simulator can stand in for a ped's look (tests only: nothing sets simLook outside tests/sim/sim.cpp).
bool simOn = false;
std::vector<uint32_t> simLook;
int simRemoves = 0;
bool supported(std::string* why) { if (simOn) return true; if (why) *why = "needs game build 1.0.2.1"; return false; }
uint64_t pedObject(const Ped&) { return 0; }
bool read(const Ped&, std::vector<uint32_t>* out, std::string* why) {
    out->clear();
    if (!simOn) { if (why) *why = "needs game build 1.0.2.1"; return false; }
    *out = simLook;
    return true;
}
std::vector<uint64_t> simDefs;  // per simLook entry; 0 = the category hash stands in for the definition
std::function<void(const std::vector<uint32_t>&)> simDress;  // what the game's dressing does in the simulator (tests set it)
bool canDress(std::string* why) { return supported(why); }
bool dress(const Ped&, const std::vector<uint32_t>& items, std::string* why) {
    if (!supported(why)) return false;
    if (simDress) simDress(items);
    return true;
}
int simRebuilds = 0;
std::function<bool(const Ped&)> simRebuild;  // what the game's rebuild does in the simulator (a test can refuse or change the look)
bool rebuild(const Ped& p, std::string* why) {
    if (!supported(why)) return false;
    ++simRebuilds;
    if (simRebuild && !simRebuild(p)) { if (why) *why = "the game didn't start the build"; return false; }
    return true;
}
// A ped other than the one simLook stands for (a hidden ped KastCity makes to read a look): its look, when a test gives one.
std::function<bool(const Ped&, std::vector<Component>*)> simLookOf;
bool look(const Ped& p, std::vector<Component>* out, std::string* why) {
    std::vector<uint32_t> cats;
    out->clear();
    if (simOn && simLookOf && simLookOf(p, out)) return true;
    if (!read(p, &cats, why)) return false;
    for (size_t i = 0; i < cats.size(); ++i) out->push_back({cats[i], i < simDefs.size() && simDefs[i] ? simDefs[i] : cats[i]});
    return true;
}
bool remove(const Ped&, const std::vector<uint32_t>& cats, std::string* why) {
    if (!simOn) { if (why) *why = "needs game build 1.0.2.1"; return false; }
    ++simRemoves;
    for (uint32_t c : cats)
        for (size_t i = simLook.size(); i-- > 0;)
            if (simLook[i] == c) {
                simLook.erase(simLook.begin() + i);
                if (i < simDefs.size()) simDefs.erase(simDefs.begin() + i);
            }
    return true;
}
// One piece onto any ped, in the simulator: a key is the item; a piece loads simLoadRequests requests after the first.
int simLoadRequests = 2;
std::map<uint32_t, int> simRequests;
std::set<uint32_t> simNoKey;  // items the game has no key for on this body
std::set<uint32_t> simKeyless;  // items whose record holds no key (a story model's own pieces)
std::set<uint32_t> simNoLoad;   // items the game takes requests for but never loads (0.12.0: NPC kit keys in game)
bool worn(const Ped& p, std::vector<Worn>* out, std::string* why) {
    out->clear();
    std::vector<Component> v;
    if (!look(p, &v, why)) return false;
    for (const Component& c : v) {
        Worn w;
        w.cat = c.cat;
        w.def = c.def;
        w.item = c.def != c.cat ? uint32_t(c.def) : 0;  // simDefs holds the item; 0 stands for a body part
        if (w.item && !simKeyless.count(w.item)) { w.key.lo = w.item | (uint64_t(0x44E21C90u) << 32); w.key.hi = 0xFF0F0011u; w.key.gender = 1; w.keyAt = 0; }
        out->push_back(w);
    }
    return true;
}
bool rawPieces(const Ped&, std::vector<RawPiece>* out, std::string* why) { out->clear(); if (why) *why = "needs game build 1.0.2.1"; return false; }
int simGender = 1;
int bodyGender(const Ped&) { return simOn ? simGender : -1; }
std::set<uint32_t> simUnregistered;  // items no registered kit defines (0.12.0): no key, never loaded, until the test registers them
int itemFits(uint32_t item, int gender) { return !simOn || gender < 0 ? -1 : simNoKey.count(item) || simUnregistered.count(item) ? 0 : 1; }
bool removeItem(const Ped&, uint32_t item, std::string* why) {
    if (!supported(why)) return false;
    for (size_t i = simDefs.size(); i-- > 0;)
        if (simDefs[i] == item) { simDefs.erase(simDefs.begin() + i); if (i < simLook.size()) simLook.erase(simLook.begin() + i); }
    return true;
}
bool canWear(std::string* why) { return supported(why); }
std::set<uint32_t> simDefaultPackOnly;  // pieces outside the catalog: the key builder has none for them in the default pack
bool pieceKey(const Ped&, uint32_t item, PieceKey* out, std::string* why, uint32_t pack) {
    *out = PieceKey{};
    if (!supported(why)) return false;
    if (!item || simNoKey.count(item) || (pack && pack != 0x44E21C90u && simNoKey.count(pack)) ||
        ((!pack || pack == 0x44E21C90u) && simDefaultPackOnly.count(item))) { if (why) *why = "the game has no such piece for this body"; return false; }
    out->lo = item;
    out->hi = 0xFF0F0001u;
    out->gender = 1;
    return true;
}
int pieceLoaded(const PieceKey& k) {
    if (simNoLoad.count(uint32_t(k.lo))) return 0;
    if (simUnregistered.count(uint32_t(k.lo))) return 0;  // as in game: the request is taken, the entry fails (state 7)
    auto it = simRequests.find(uint32_t(k.lo));
    return it != simRequests.end() && it->second >= simLoadRequests ? 1 : 0;
}
bool requestPiece(const PieceKey& k, std::string* why) {
    if (!supported(why)) return false;
    ++simRequests[uint32_t(k.lo)];
    return true;
}
#endif

bool wearPiece(const Ped& p, const PieceKey& k) {
    if (!k.lo || !game::exists(p)) return false;
    return vh::invoke<BOOL>(kWearNative, p, k.lo, k.hi, TRUE) != FALSE;
}
void removePiece(const Ped& p, uint32_t item) {
    if (item && game::exists(p)) vh::invoke<void>(kTakeOffNative, p, item);
}
bool covers(uint32_t c) { return covering(c); }
bool bodyPart(uint32_t c) { return find(std::begin(kBody), std::end(kBody), c) != nullptr; }
// The body parts only a fresh build changes (the head and the body itself). The rest of kBody (eyes, teeth, lashes,
// nails, colouring, make-up) are put on piece by piece like anything else: a nail job applied with KastCity is one,
bool buildPart(uint32_t c) {
    static const uint32_t built[] = {
        kBaseTops, kBaseBottoms, 0xB094E700u, 0x6EDE472Eu, 0x05DCC7A8u, 0x121D2B2Bu,                  // basetops, basebottoms (alt, proxy)
        kBodyUppers, kBodyLowers, 0xCFDFF07Du, 0x4B894C48u, 0x71D870ADu, 0xA684DF51u,               // bodyuppers, bodylowers (alt, proxy)
        0xAC82AD6Bu, 0x20AAFA4Du, 0x5E03C64Bu,                                                      // fullbody (alt, proxy)
        0x378AD10Cu, 0xC43CD230u, 0x61326BC9u,                                                      // heads (alt, proxy)
    };
    return std::find(std::begin(built), std::end(built), c) != std::end(built);
}
bool hair(uint32_t c) { return find(std::begin(kHair), std::end(kHair), c) != nullptr; }
bool listable(uint32_t c) { return covering(c) || accessory(c) || find(std::begin(kHair), std::end(kHair), c) != nullptr; }
bool hasBody(const std::vector<uint32_t>& categories) {
    return (has(categories, kBaseTops) && has(categories, kBaseBottoms)) || (has(categories, kBodyUppers) && has(categories, kBodyLowers));
}

// What comes off a ped wearing these categories: every accessory, and the clothing too when both body layers are there.
// bodyKnown: the caller knows the body is there although the list shows no body layers. Jason's live look has neither
// basetops nor basebottoms (in game, 2026-12-07: Take Off Everything did nothing on him), and a story character's body
// comes from its wardrobe, so Jason and Lucia are stripped regardless. Any other ped needs both layers.
StripResult plan(const std::vector<uint32_t>& before, bool bodyKnown) {
    StripResult r;
    r.seen = before;
    r.base = hasBody(before);
    r.bodyAssumed = !r.base && bodyKnown;
    const bool strip = r.base || bodyKnown;
    for (uint32_t c : before) {
        const bool take = accessory(c) || (strip && covering(c));
        if (take && !has(r.requested, c)) r.requested.push_back(c);
        if (!strip && covering(c) && !has(r.leftOn, c)) r.leftOn.push_back(c);  // no body under it
    }
    return r;
}

// Worker fiber (waits): take off every clothing category the ped has, check it a few times, report.
StripResult strip(const Ped& p, bool bodyKnown) {
    std::vector<uint32_t> before;
    std::string why;
    if (!read(p, &before, &why)) {
        StripResult f;
        f.why = why;
        return f;
    }
    StripResult r = plan(before, bodyKnown);
    if (r.requested.empty()) {
        r.ok = true;
        return r;
    }
    if (!remove(p, r.requested, &r.why)) return r;
    // Read back. The game rebuilds the ped's look over the next frames; anything that returns gets one more call.
    std::vector<uint32_t> now;
    bool again = false;
    for (int sample = 0; sample < 4; ++sample) {
        WAIT(sample == 0 ? 300 : sample == 1 ? 700 : 1500);
        if (!game::exists(p)) { r.why = "the ped is gone"; return r; }
        if (!read(p, &now, &r.why)) return r;
        std::vector<uint32_t> back;
        for (uint32_t c : r.requested) if (has(now, c)) back.push_back(c);
        if (!back.empty() && !again && sample < 3) {
            util::log("metaped: %zu categories back after %d samples, removing them again", back.size(), sample + 1);
            remove(p, back, nullptr);
            again = true;
        }
    }
    for (uint32_t c : r.requested) (has(now, c) ? r.returned : r.removed).push_back(c);
    r.baseKept = !r.base || hasBody(now);
    if (r.bodyAssumed) util::log("metaped: stripped without body layers listed; now %zu components: %s", now.size(), list(now).c_str());
    r.ok = true;
    return r;
}

int clothing(const std::vector<uint32_t>& cats) { return int(plan(cats, true).requested.size()); }

bool differs(const std::vector<Component>& a, const std::vector<Component>& b) {
    auto key = [](std::vector<Component> v) {
        std::vector<std::pair<uint32_t, uint64_t>> k;
        for (const Component& c : v) k.emplace_back(c.cat, c.def);
        std::sort(k.begin(), k.end());
        return k;
    };
    return key(a) != key(b);
}

std::vector<uint32_t> cats(const std::vector<Component>& v) {
    std::vector<uint32_t> out;
    for (const Component& c : v) out.push_back(c.cat);
    return out;
}

std::string list(const std::vector<uint32_t>& v) {
    std::string s;
    for (uint32_t c : v) s += (s.empty() ? "" : " ") + name(c);
    return s;
}

}  // namespace metaped

// === KastCity Unit: looks ===
namespace looks {

const char* text(Result r) {
    switch (r) {
    case Result::Done: return "done";
    case Result::Unsupported: return "unavailable";
    case Result::NoPed: return "no ped";
    case Result::NoLooks: return "no looks of its own";
    case Result::NoSuchLook: return "no such look";
    case Result::NotLoaded: return "didn't load";
    case Result::Refused: return "the game didn't take it";
    case Result::Faulted: return "faulted";
    }
    return "?";
}

namespace {
constexpr int kMostLooks = 128;           // the look table's index is 16 bits; no model comes near this
constexpr double kFirstTry = 0.75;        // seconds after asking for the files: the first try, if they don't report in
constexpr double kRetryEvery = 0.25;      // seconds between tries while the game says not yet
constexpr double kGiveUpAfter = 10.0;     // seconds after asking for the files
constexpr double kAskEvery = 1.0;         // seconds between asks for the files while they aren't in
constexpr int kMostRefusals = 3;          // asks in a row the game turns away before giving up
constexpr double kKeyAgainEvery = 0.2;    // a faulted key read: asked again this often...
constexpr int kKeyReads = 3;              // ...this many times

// The look being put on: its key (DirectEquipItem copies it), and for the simulator who and which look.
struct Held {
    alignas(16) uint8_t key[16];
    Ped ped;
    int index;
    double readyAt;   // simulator: when its files are in
    uint64_t donor;   // simulator: another model's look (Wear Their Look), 0 the ped's own
};

// The ped's object, its model (number and record, checked against each other) and the hash its looks are filed under.
struct Target { uint64_t ped = 0, record = 0, self = 0; uint32_t number = 0, filed = 0; };

// The looks of a model, read once (the look table doesn't change while the game runs).
struct Known { uint32_t number = 0, filed = 0; std::vector<uint32_t> ids; };
std::map<uint64_t, Known> g_known;  // by model record

bool g_faulted = false;  // a fault in a call that isn't asked again switches it off for the session
std::string g_why;
}  // namespace

// ---- the game: its calls, one function each (the simulator has its own versions further down) -----------------------
#if defined(_WIN32) && defined(_MSC_VER)
namespace {
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kResolveRva = 0x0526E340, kModelRva = 0x000BF810, kLookRva = 0x05B56080, kRecordRva = 0x02778940,
                   kDressRva = 0x019E4E60, kResidentRva = 0x019E4DD0;
constexpr uint32_t kModelInfoOff = 0x20;  // CPed -> its model's record
constexpr uint32_t kFiledOff = 0x21C;     // record -> the hash its looks are filed under (0: no looks)
constexpr uint32_t kStampOff = 0x3D8;     // outfit record -> the stamp DirectEquipItem checks
constexpr uint32_t kNoModel = 0x3FFFFF;
constexpr uint8_t kWholeLook = 2;         // DirectEquipItem mode: the whole look

const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kRecordSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xCA};
const uint8_t kDressSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB4, 0x24, 0xD8, 0x00, 0x00, 0x00};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20};

struct Delegate { const void* ctx; uint64_t invoke, copy, destroy; };
static_assert(sizeof(Delegate) == 32, "DirectEquipItem copies a delegate as 32 bytes");
using ResolveFn = uint64_t(__fastcall*)(const void*);
using ModelFn = uint64_t(__fastcall*)(uint64_t, uint32_t*, uint8_t);
using LookFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t);
using RecordFn = uint64_t(__fastcall*)(const uint8_t*);
using DressFn = uint8_t(__fastcall*)(uint64_t, const uint8_t*, uint8_t, uint64_t, const Delegate*, const Delegate*);
using ResidentFn = uint8_t(__fastcall*)(const uint8_t*);

uint64_t g_base = 0;
int g_state = 0;  // 0 unchecked, 1 ready, -1 not this build

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}
bool same(uint64_t rva, const uint8_t* sig, size_t n) { return readable(g_base + rva, n) && memcmp(reinterpret_cast<const void*>(g_base + rva), sig, n) == 0; }

bool check() {
    if (g_faulted) { g_why = "switched off after a fault this session (ViceHook.log)"; return false; }
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !readable(g_base, 0x400)) { g_why = "game image not found"; return false; }
    memcpy(&pe, reinterpret_cast<const void*>(g_base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60)) { g_why = "game image unreadable"; return false; }
    memcpy(&stamp, reinterpret_cast<const void*>(g_base + pe + 8), 4);
    memcpy(&size, reinterpret_cast<const void*>(g_base + pe + 0x18 + 0x38), 4);
    if (stamp != KASTCITY_GAME_BUILD || size < kImageSize) { g_why = "needs game build 1.0.2.1"; return false; }
    if (!same(kResolveRva, kResolveSig, sizeof kResolveSig) || !same(kModelRva, kModelSig, sizeof kModelSig) ||
        !same(kLookRva, kLookSig, sizeof kLookSig) || !same(kRecordRva, kRecordSig, sizeof kRecordSig) ||
        !same(kDressRva, kDressSig, sizeof kDressSig) || !same(kResidentRva, kResidentSig, sizeof kResidentSig)) {
        g_why = "the game's look routines aren't where 1.0.2.1 has them";
        util::log("looks: signature check failed, switched off");
        return false;
    }
    g_state = 1;
    return true;
}

// ---- calls into the game. No C++ objects with destructors live in these functions (SEH rules). ----------------------
uint64_t guardedResolve(uint64_t a, uint64_t b) {
    alignas(16) uint64_t ref[2] = {a, b};
    __try {
        return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(ref);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return 0;
    }
}
// 1 found, 0 not in the game's model list, -1 a fault.
int guardedModel(uint64_t key, uint32_t* number, uint64_t* record) {
    __try {
        uint32_t n = kNoModel;
        const uint64_t r = reinterpret_cast<ModelFn>(g_base + kModelRva)(key, &n, 1);
        *number = n & kNoModel;
        *record = r;
        return r && *number != kNoModel ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// Reading a look's key: a fault here is asked again a few times, so it doesn't switch the feature off.
int guardedLook(uint32_t number, uint32_t index, uint8_t* key16) {
    __try {
        memset(key16, 0, 16);
        reinterpret_cast<LookFn>(g_base + kLookRva)(key16, number, index);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
// 1 loaded, 0 not yet, -1 a fault.
int guardedResident(const uint8_t* key16) {
    __try {
        return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key16) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}
// 1 taken, 0 not taken (yet), 2 no outfit record yet (its files aren't in), -1 a fault.
int guardedDress(uint64_t ped, const uint8_t* key16) {
    alignas(16) Delegate none[2] = {};
    __try {
        const uint64_t record = reinterpret_cast<RecordFn>(g_base + kRecordRva)(key16);
        if (!readable(record + kStampOff, 8)) return 2;
        const uint64_t stamp = *reinterpret_cast<const uint64_t*>(record + kStampOff);
        return reinterpret_cast<DressFn>(g_base + kDressRva)(ped, key16, kWholeLook, stamp, &none[0], &none[1]) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_faulted = true;
        return -1;
    }
}

// The model record of a CPed, 0 if it can't be read.
uint64_t modelInfo(uint64_t ped) {
    uint64_t info = 0;
    if (ped && readable(ped + kModelInfoOff, 8)) memcpy(&info, reinterpret_cast<const void*>(ped + kModelInfoOff), 8);
    return info;
}

bool gameCheck(std::string* why) {
    const bool ok = check();
    if (!ok && why) *why = g_why;
    if (ok && !metaped::canWear(why)) return false;  // the files are asked for with the wardrobe's request
    return ok;
}
Result gameTarget(const Ped& p, Target* t, std::string* why) {
    t->ped = guardedResolve(p.a, p.b);
    if (!t->ped) { if (why) *why = g_faulted ? "fault reading the ped (switched off)" : "the game has no ped there"; return g_faulted ? Result::Faulted : Result::NoPed; }
    const uint64_t info = modelInfo(t->ped);
    const int r = guardedModel(game::modelOf(p), &t->number, &t->record);
    if (r < 0) { if (why) *why = "the game's model lookup faulted (switched off for this session)"; util::log("looks: model lookup faulted; switched off"); return Result::Faulted; }
    if (!r || !info || t->record != info) { if (why) *why = "its model isn't one the game can read the looks of"; return Result::NoLooks; }
    if (readable(t->record + kFiledOff, 4)) memcpy(&t->filed, reinterpret_cast<const void*>(t->record + kFiledOff), 4);
    t->self = info;
    return Result::Done;
}
// and put on p by the same whole-look dressing, the way the Protagonist Swap Mod dresses a lead in another character's look.
Result gameTargetFor(const Ped& p, uint64_t donor, Target* t, std::string* why) {
    t->ped = guardedResolve(p.a, p.b);
    if (!t->ped) { if (why) *why = g_faulted ? "fault reading the ped (switched off)" : "the game has no ped there"; return g_faulted ? Result::Faulted : Result::NoPed; }
    t->self = modelInfo(t->ped);
    if (!t->self) { if (why) *why = "the ped's model can't be read"; return Result::NoPed; }
    const int r = guardedModel(donor, &t->number, &t->record);
    if (r < 0) { if (why) *why = "the game's model lookup faulted (switched off for this session)"; util::log("looks: model lookup faulted; switched off"); return Result::Faulted; }
    if (!r) { if (why) *why = "that model isn't loaded in the game's model list"; return Result::NoLooks; }
    if (readable(t->record + kFiledOff, 4)) memcpy(&t->filed, reinterpret_cast<const void*>(t->record + kFiledOff), 4);
    return Result::Done;
}
int gameKey(const Target& t, int index, uint8_t* key16) { return guardedLook(t.number, uint32_t(index), key16); }
// 1 the game took the request, 0 it turned it away (why), -1 it faulted (metaped.cpp switches itself off).
int gameRequest(Held& h, std::string* why) {
    metaped::PieceKey k;
    memcpy(&k.lo, h.key, 8);
    memcpy(&k.hi, h.key + 8, 4);
    if (metaped::requestPiece(k, why)) return 1;
    return metaped::canWear(nullptr) ? 0 : -1;
}
int gameResident(const Held& h) { return guardedResident(h.key); }
// 1 the same ped with the same model (its object in *ped), 0 gone or another model, -1 a fault.
int gamePed(const Ped& p, const Target& t, uint64_t* ped) {
    *ped = guardedResolve(p.a, p.b);
    if (g_faulted) return -1;
    return *ped && modelInfo(*ped) == t.self ? 1 : 0;
}
int gameDress(uint64_t ped, const Held& h) { return guardedDress(ped, h.key); }
// Kit pins: look 0 of the model as a key, asked for with the wardrobe's request (its +4 is the model's kit hash, so the
// game streams and registers the kit; RE_REPORT 2.3). 1 asked, 0 no such model / look, -1 unavailable.
int gamePin(uint64_t model, std::string* why) {
    uint32_t number = 0;
    uint64_t record = 0;
    const int r = guardedModel(model, &number, &record);
    if (r < 0) { if (why) *why = "the game's model lookup faulted (switched off for this session)"; return -1; }
    if (!r) { if (why) *why = "that model isn't in the game's model list"; return 0; }
    alignas(16) uint8_t key[16];
    int got = -1;
    for (int i = 0; i < 3 && got < 0; ++i) got = guardedLook(number, 0, key);
    uint32_t id = 0;
    memcpy(&id, key, 4);
    if (got < 0 || !id) { if (why) *why = "that model has no look of its own"; return 0; }
    metaped::PieceKey k;
    memcpy(&k.lo, key, 8);
    memcpy(&k.hi, key + 8, 4);
    if (metaped::requestPiece(k, why)) return 1;
    return metaped::canWear(nullptr) ? 0 : -1;
}
}  // namespace

#else  // the simulator, and builds that aren't MSVC: a stand-in for the game (tests only: tests/sim/sim.cpp sets these)
bool simOn = false;
std::map<uint64_t, int> simLooks;               // model key -> how many looks it has
double simLoadSeconds = 0.3;                    // how long a look's files take to come in
int simRefuseAsks = 0;                          // the next asks for the files the game turns away
int simRefusals = 0;                            // the next dress calls the game says not yet to, with the files in
int simDresses = 0, simAsks = 0, simDressCalls = 0;
uint64_t simLastDonor = 0;  // the model whose look the last dressing put on (0: the ped's own)
std::function<void(const Ped&, int)> simDress;  // what putting look N on does to the ped's look
std::set<uint64_t> simPinned;                   // kit pins (0.12.0): the models asked for
std::function<void(uint64_t)> simPin;           // what asking for a model's look does (the test registers its kit's items)
namespace {
bool gameCheck(std::string* why) {
    if (simOn) return true;
    if (why) *why = "needs game build 1.0.2.1";
    return false;
}
Result gameTarget(const Ped& p, Target* t, std::string*) {
    t->ped = p.a;
    t->record = game::modelOf(p);
    t->number = 1;
    const auto it = simLooks.find(t->record);
    t->filed = it != simLooks.end() && it->second > 0 ? 0xF11ED000u : 0;
    t->self = t->record;
    return Result::Done;
}
Result gameTargetFor(const Ped& p, uint64_t donor, Target* t, std::string*) {
    t->ped = p.a;
    t->self = game::modelOf(p);
    t->record = donor;
    t->number = 2;
    const auto it = simLooks.find(donor);
    t->filed = it != simLooks.end() && it->second > 0 ? 0xF11ED000u ^ uint32_t(donor) : 0;
    return Result::Done;
}
int gameKey(const Target& t, int index, uint8_t* key16) {
    memset(key16, 0, 16);
    const auto it = simLooks.find(t.record);
    if (it == simLooks.end() || index >= it->second) return 1;  // the invalid key
    const uint32_t id = 0x10C00000u + uint32_t(index);
    memcpy(key16, &id, 4);
    memcpy(key16 + 4, &t.filed, 4);
    return 1;
}
int gameRequest(Held& h, std::string* why) {
    ++simAsks;
    if (simRefuseAsks > 0) { --simRefuseAsks; if (why) *why = "the game wouldn't load it"; return 0; }
    if (h.readyAt <= 0) h.readyAt = util::now() + simLoadSeconds;  // the first ask the game takes starts the load
    return 1;
}
int gameResident(const Held& h) { return h.readyAt > 0 && util::now() >= h.readyAt ? 1 : 0; }
int gamePed(const Ped& p, const Target& t, uint64_t* ped) {
    *ped = p.a;
    return game::exists(p) && game::modelOf(p) == t.self ? 1 : 0;
}
int gamePin(uint64_t model, std::string* why) {
    if (!simOn) { if (why) *why = "needs game build 1.0.2.1"; return -1; }
    if (!model) { if (why) *why = "that model isn't in the game's model list"; return 0; }
    simPinned.insert(model);
    if (simPin) simPin(model);
    return 1;
}
int gameDress(uint64_t, const Held& h) {
    ++simDressCalls;
    if (h.readyAt <= 0 || util::now() < h.readyAt) return 2;
    if (simRefusals > 0) { --simRefusals; return 0; }
    ++simDresses;
    simLastDonor = h.donor;
    if (simDress) simDress(h.ped, h.index);
    return 1;
}
}  // namespace
#endif

// ---- what the menu uses: the same on the game and in the simulator ---------------------------------------------------
namespace {
Result target(const Ped& p, Target* t, std::string* why) {
    *t = Target{};
    if (!gameCheck(why)) return g_faulted ? Result::Faulted : Result::Unsupported;
    if (!game::exists(p)) { if (why) *why = "no ped"; return Result::NoPed; }
    return gameTarget(p, t, why);
}

// The model's looks in the game's order: look N while it's filed under the model's own hash (past the last one the game
// gives its invalid key). False when the game's look routine faulted (asked again next time).
bool ids(const Target& t, std::vector<uint32_t>* out, std::string* why) {
    auto it = g_known.find(t.record);
    if (it != g_known.end() && it->second.number == t.number && it->second.filed == t.filed) {
        *out = it->second.ids;
        return true;
    }
    out->clear();
    alignas(16) uint8_t key[16];
    for (int i = 0; t.filed && i < kMostLooks; ++i) {
        if (gameKey(t, i, key) < 0) {
            util::log("looks: reading look %d of model %u faulted", i, t.number);
            if (why) *why = "the game's looks couldn't be read just now: try again";
            out->clear();
            return false;
        }
        uint32_t id = 0, under = 0;
        memcpy(&id, key, 4);
        memcpy(&under, key + 4, 4);
        if (!id || under != t.filed || (i > 0 && id == out->front())) break;
        out->push_back(id);
    }
    Known& k = g_known[t.record];
    k.number = t.number;
    k.filed = t.filed;
    k.ids = *out;
    util::log("looks: model %u (record %llX, filed under %08X): %zu looks", t.number, (unsigned long long)t.record, t.filed, out->size());
    return true;
}
}  // namespace

bool supported(std::string* why) { return gameCheck(why); }
int pinKit(uint64_t model, std::string* why) {
    if (!gameCheck(why)) return -1;
    return gamePin(model, why);
}

bool list(const Ped& p, std::vector<uint32_t>* out, std::string* why) {
    out->clear();
    Target t;
    const Result r = target(p, &t, why);
    if (r == Result::NoLooks) return true;  // a model the game can't give looks to: none
    if (r != Result::Done) return false;
    return ids(t, out, why);
}

// The looks whose files are in now. A ped of this model near you wears one of them, so the look an NPC wears is among
bool loaded(const Ped& p, std::vector<int>* out, std::string* why) {
    out->clear();
    Target t;
    const Result r = target(p, &t, why);
    if (r == Result::NoLooks) return true;
    if (r != Result::Done) return false;
    std::vector<uint32_t> known;
    if (!ids(t, &known, why)) return false;
    for (int i = 0; i < int(known.size()); ++i) {
        Held h{};
        h.ped = p;
        h.index = i;
        if (gameKey(t, i, h.key) <= 0) continue;
        uint32_t got = 0;
        memcpy(&got, h.key, 4);
        if (got != known[size_t(i)]) continue;
        const int in = gameResident(h);
        if (in < 0) { if (why) *why = "the game's loader faulted (switched off for this session)"; return false; }
        if (in == 1) out->push_back(i);
    }
    return true;
}

int count(const Ped& p, std::string* why) {
    std::vector<uint32_t> v;
    return list(p, &v, why) ? int(v.size()) : -1;
}

namespace {
Result wearTarget(const Ped& p, const Target& t, uint64_t donor, int index, std::string* why);
}
Result wear(const Ped& p, int index, std::string* why) {
    Target t;
    const Result r = target(p, &t, why);
    if (r != Result::Done) return r;
    return wearTarget(p, t, 0, index, why);
}
Result wearFrom(const Ped& p, uint64_t donor, int index, std::string* why) {
    if (!gameCheck(why)) return g_faulted ? Result::Faulted : Result::Unsupported;
    if (!game::exists(p)) { if (why) *why = "no ped"; return Result::NoPed; }
    Target t;
    const Result r = gameTargetFor(p, donor, &t, why);
    if (r != Result::Done) return r;
    return wearTarget(p, t, donor, index, why);
}
int countOf(const Ped& p, uint64_t donor, std::string* why) {
    if (!gameCheck(why) || !game::exists(p)) return -1;
    Target t;
    const Result r = gameTargetFor(p, donor, &t, why);
    if (r == Result::NoLooks) return 0;
    if (r != Result::Done) return -1;
    std::vector<uint32_t> v;
    return ids(t, &v, why) ? int(v.size()) : -1;
}
namespace {
Result wearTarget(const Ped& p, const Target& t, uint64_t donor, int index, std::string* why) {
    std::vector<uint32_t> known;
    if (!ids(t, &known, why)) return Result::NotLoaded;
    if (known.empty()) { if (why) *why = "this model has no looks of its own"; return Result::NoLooks; }
    if (index < 0 || index >= int(known.size())) {
        if (why) *why = util::fmt("this model has looks 0 to %d", int(known.size()) - 1);
        return Result::NoSuchLook;
    }
    Held h{};
    h.ped = p;
    h.index = index;
    h.donor = donor;
    const uint32_t id = known[size_t(index)];

    // The look's key. Reading it can fault the first time after a model change and work a moment later (the PR's
    // author, in game): read again 0.2 s apart a few times.
    uint64_t ped = 0;
    for (int reads = 1;; ++reads) {
        if (gameKey(t, index, h.key) > 0) break;
        util::log("looks: reading the key of look %d (%08X) of model %u faulted (try %d of %d)", index, id, t.number, reads, kKeyReads);
        if (reads >= kKeyReads) {
            if (why) *why = "the game's looks couldn't be read just now: try again";
            return Result::NotLoaded;
        }
        WAIT(int(kKeyAgainEvery * 1000));
        const int same = gamePed(p, t, &ped);
        if (same < 0) { if (why) *why = "fault reading the ped (switched off)"; return Result::Faulted; }
        if (!same) { if (why) *why = game::exists(p) ? "it changed model" : "the ped is gone"; return Result::NoPed; }
    }
    uint32_t got = 0, under = 0;
    memcpy(&got, h.key, 4);
    memcpy(&under, h.key + 4, 4);
    if (got != id || under != t.filed) {
        g_known.erase(t.record);
        if (why) *why = "the game's looks for this model changed: open the page again";
        return Result::NoSuchLook;
    }

    // Its files asked for (again every second while they aren't in), then the ped dressed: as soon as the files are in,
    // or tried after 0.75 s and every 0.25 s while the game says not yet. The ped is looked up again each time: it can be
    // rebuilt, change model or go. Waits on the worker fiber.
    const double t0 = util::now();
    double nextTry = t0 + kFirstTry, nextAsk = t0;
    int calls = 0, asks = 0, refusals = 0, last = 2, resident = 0;
    std::string askWhy;
    for (;;) {
        const double now = util::now();
        resident = gameResident(h);
        if (resident < 0) { if (why) *why = "the game's loader faulted (switched off for this session)"; return Result::Faulted; }
        if (resident == 0 && now >= nextAsk) {
            askWhy.clear();
            const int r = gameRequest(h, &askWhy);
            ++asks;
            nextAsk = now + kAskEvery;
            if (r < 0) {
                if (why) *why = "the game's loader faulted (switched off for this session)";
                util::log("looks: asking for the files of look %d (%08X) faulted: %s", index, id, askWhy.c_str());
                return Result::Faulted;
            }
            refusals = r ? 0 : refusals + 1;
            if (refusals >= kMostRefusals) {
                util::log("looks: the game turned away the files of look %d (%08X) of model %u %d times: %s", index, id, t.number, refusals, askWhy.c_str());
                if (why) *why = "the game wouldn't load it";
                return Result::NotLoaded;
            }
        }
        if (resident == 1 && !calls && nextTry > now) nextTry = now;  // in already: no need to wait for the first try
        if (now >= nextTry) {
            const int same = gamePed(p, t, &ped);
            if (same < 0) { if (why) *why = "fault reading the ped (switched off)"; return Result::Faulted; }
            if (!same) {
                if (why) *why = game::exists(p) ? "it changed model" : "the ped is gone";
                return Result::NoPed;
            }
            last = gameDress(ped, h);
            ++calls;
            if (last < 0) {
                if (why) *why = "the game's dressing faulted (switched off for this session)";
                util::log("looks: dressing faulted on look %d (%08X); switched off", index, id);
                return Result::Faulted;
            }
            if (last == 1) {
                util::log("looks: ped %llX (model %u) in look %d (%08X) after %.2f s, %d call%s, %d ask%s, files %s", (unsigned long long)ped, t.number,
                          index, id, util::now() - t0, calls, calls == 1 ? "" : "s", asks, asks == 1 ? "" : "s", resident == 1 ? "in" : "not reported in");
                return Result::Done;
            }
            nextTry = now + kRetryEvery;
        }
        if (now - t0 >= kGiveUpAfter) break;
        WAIT(100);
    }
    util::log("looks: look %d (%08X) of model %u not put on after %.1f s: %d call%s, %d ask%s, last %s, files %s", index, id, t.number, util::now() - t0,
              calls, calls == 1 ? "" : "s", asks, asks == 1 ? "" : "s", last == 2 ? "no outfit record" : "not taken", resident == 1 ? "in" : "not in");
    if (last == 2) {
        if (why) *why = "its files didn't load";
        return Result::NotLoaded;
    }
    if (why) *why = "the game didn't take it (the ped may be too far away to change)";
    return Result::Refused;
}

}  // namespace

}  // namespace looks

// === KastCity Unit: wearlook ===
namespace wearlook {
namespace {
constexpr uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;
constexpr double kEvery = 1.0;            // seconds between looks at the character (0.11.1: was 0.5)
constexpr double kAgainAfter = 3.0;       // at least this long between two put-backs
constexpr int kMostPerMinute = 5;         // more put-backs than this in a minute: the game is fighting it (pause)
constexpr double kAfterControl = 4.0;     // seconds in control before a saved look goes on (after a load)
// inventory of both leads every 5 s, for as long as a look had ever been worn; and a piece it couldn't take off (one the
// lead's own record has, a tattoo or make-up the look shares) sent it into rebuilding the lead again and again, each
// build a stall of its own. Now: one read a second, the wardrobe only asked when a piece of the look is really there,
// and a piece the game puts back after every fix is left alone, for good (kept in wear_look.ini as <lead>_settled).
constexpr double kGuardEvery = 1.0;       // seconds between the guard's looks at a lead wearing no look
constexpr int kSameAgain = 3;             // the same pieces back this many times, each soon after a fix: the game's (or the lead's own): left alone
constexpr double kSameWithin = 60.0;      // "soon": back within this long of the last fix (a save loaded much later is a new relapse, not this)
constexpr double kRetryHidden = 600.0;    // a hidden ped's read that failed is tried again after this long (and at once on your own Restore)
constexpr int kGuardMost = 4;             // more fixes than this in kGuardWindow: paused (kept) until Restore, and said
constexpr double kGuardWindow = 300.0;
constexpr double kSelfSaveEvery = 30.0;   // what they wear without the look, written at most this often

struct State { uint64_t model = 0; int look = 0; bool on = false; };
State g_st[2];                      // 0 Lucia, 1 Jason
std::vector<uint64_t> g_expect[2];  // the look's head / body / hair pieces, as they were once it went on
uint64_t g_expectHead[2] = {0, 0};  // 0.13.1: the look's own head among them (0: it brought none)
std::map<uint64_t, uint32_t> g_defCat;  // a watched piece's category, for the log when the look comes off
bool isHeadCat(uint32_t c) { return c == 0x378AD10Cu || c == 0xC43CD230u || c == 0x61326BC9u; }
// knew a look by the definitions' addresses, and the game reuses them: in game (16 Dec) Sexyy Red's head and Cs Mandy's
// were both at ...34D02900, and after a dressing the lead's own face could sit where the look's had been. Then the look
// read as on over Lucia's own face, or a new look had nothing of its own to watch (the report on Lucia: her face back,
// the NPC's clothes left, Wear Their Look quiet). Items don't move.
bool ids(const Ped& p, std::vector<metaped::Component>* out) {
    out->clear();
    std::vector<metaped::Worn> v;
    if (!game::exists(p) || !metaped::worn(p, &v, nullptr)) return false;
    for (const metaped::Worn& x : v) out->push_back({x.cat, x.item ? uint64_t(x.item) : x.def});
    return true;
}
bool g_watching[2];                 // the look went on this session (g_expect is its pieces; empty: nothing of its own to watch)
bool g_paused[2] = {false, false};
bool g_keep = true;                 // Keep It On (the watcher)
bool g_match = true;                // Match Body: a woman's look on Lucia, a man's on Jason (switching first)
int g_mode = 0;                     // Model Changer > Mode: 0 Wear Their Look, 1 Become Them
bool g_loaded = false;
double g_next = 0, g_lastApply = 0, g_winStart = 0, g_controlSince = 0;
int g_winCount = 0;
Ped g_lastMe;
bool g_applying = false;

// The way back, per lead (0 Lucia, 1 Jason): see the file's notes.
struct Back {
    bool guard = false;               // they've worn a look: watched while they wear none
    std::vector<uint32_t> donor;      // every piece of the look last worn (read off a hidden ped of its model)
    uint64_t donorModel = 0;          // the look those pieces are of: its model and look number
    int donorLook = -1;
    std::vector<uint32_t> base;       // body pieces every ped of the lead's own model has: never taken off
    std::vector<metaped::Worn> self;  // what they wore when last seen with nothing of the look on them (the guard puts this back)
    double selfSaved = -1e9;
    bool selfDirty = false;           // `self` changed since it was last written
    std::vector<metaped::Worn> before;  // every piece on them just before their first look went on: what Restore puts back exactly,
                                        // and pieces that are always theirs (a piece the look shares with them is never taken off)
    bool restored = false;              // Restore has put them back in `before` once: from then on it's them as last seen clean
    std::vector<uint32_t> wardrobe;   // what their wardrobe says they wear (read when a piece of the look is seen, not on a timer)
    double wardrobeAt = -1e9;
    bool wardrobeOk = false;          // the last read worked
    int bad = 0;                      // samples in a row with a piece of the look on them
    int fixes = 0;                    // the guard's put-backs in the current window (kGuardWindow)
    double winStart = 0;
    bool paused = false;
    bool learning = false;              // the look's pieces are being read
    double learnedAt = -1e9;            // when that was last asked (asked again after kRetryHidden if it found nothing)
    std::vector<uint32_t> chosen;     // clothes, accessories and hair you put on since (an outfit): never the look's to take off
    // scripted outfit): never acted on by the guard again (Restore Original Character still takes them off). Cleared
    // when a new look goes on.
    std::vector<uint32_t> settled;
    std::vector<uint32_t> lastFixed;  // the pieces the guard's last fix was for
    int sameAgain = 0;                // times in a row those same pieces came back soon after a fix
    double lastFixAt = -1e9;          // when the guard's last fix finished
    int fixFailedInRow = 0;           // the guard's fixes in a row that didn't hold even at the time (restoreLead false)
    uint64_t cleanSig = 0;            // what they wore when the guard last found them clean (nothing to do while it holds)
    double baseTriedAt = -1e9;        // their own model's hidden ped last asked (a failure isn't retried on every fix)
    uint64_t donorTried = 0;          // the look whose hidden ped was last asked (model ^ look), and when
    double donorTriedAt = -1e9;
};
Back g_back[2];
// every time the look does (a load, the watcher's put-back, the repair), kept in wear_look.ini (<lead>_add / _off), and
// are dropped when another look goes on. Pieces put on are kept by the item you picked (its pack in the key's top half).
struct Custom { std::vector<metaped::Worn> add; std::vector<uint32_t> off; };
Custom g_custom[2];
double g_backNext = 0;
bool g_rebuildRefused = false;  // the last restoreLead's fresh build was refused (dead, no record): not the record's doing

const char* whoName(int w) { return w == 1 ? "Jason" : "Lucia"; }
std::wstring path() { return util::dataDir() + L"wear_look.ini"; }
void load() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(path());
    for (int w = 0; w < 2; ++w) {
        const std::string k = w ? "jason" : "lucia";
        g_st[w].model = strtoull(ini.get(k + "_model").c_str(), nullptr, 16);
        g_st[w].look = ini.geti(k + "_look", 0);
        g_st[w].on = g_st[w].model && ini.geti(k + "_on", 0) != 0;
    }
    g_keep = ini.geti("keep", 1) != 0;
    g_match = ini.geti("match", 1) != 0;
    g_mode = ini.geti("mode", 0) == 1 ? 1 : 0;
    auto pieces = [&ini](const std::string& k) {  // item:category[:key lo:key hi:gender],...
        std::vector<metaped::Worn> v;
        for (const std::string& x : util::split(ini.get(k), ',')) {
            const std::vector<std::string> f = util::split(util::trim(x), ':');
            if (f.size() < 2) continue;
            metaped::Worn piece;
            piece.item = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
            piece.cat = uint32_t(strtoul(f[1].c_str(), nullptr, 16));
            if (f.size() >= 5) {
                piece.key.lo = strtoull(f[2].c_str(), nullptr, 16);
                piece.key.hi = uint32_t(strtoul(f[3].c_str(), nullptr, 16));
                piece.key.gender = atoi(f[4].c_str());
                piece.keyAt = piece.key.lo ? 0 : -1;
            }
            if (piece.item) v.push_back(piece);
        }
        return v;
    };
    auto items = [&ini](const std::string& k) {
        std::vector<uint32_t> v;
        for (const std::string& x : util::split(ini.get(k), ','))
            if (const uint32_t i = uint32_t(strtoul(util::trim(x).c_str(), nullptr, 16))) v.push_back(i);
        return v;
    };
    for (int w = 0; w < 2; ++w) {
        const std::string k = w ? "jason" : "lucia";
        // A lead with a look saved (on or off) has worn one: files from before the guard count.
        g_back[w].guard = ini.geti(k + "_guard", g_st[w].model ? 1 : 0) != 0;
        // Only an exact list counts (with the look it's of). An earlier build's guess (no _donor_look) is dropped.
        g_back[w].donorModel = strtoull(ini.get(k + "_donor_model").c_str(), nullptr, 16);
        g_back[w].donorLook = ini.geti(k + "_donor_look", -1);
        g_back[w].donor = g_back[w].donorModel && g_back[w].donorLook >= 0 ? items(k + "_donor") : std::vector<uint32_t>{};
        if (g_back[w].donor.empty()) g_back[w].donorModel = 0, g_back[w].donorLook = -1;
        g_back[w].base = items(k + "_base");
        g_back[w].before = pieces(k + "_before");
        g_back[w].restored = ini.geti(k + "_restored", 0) != 0;
        g_back[w].paused = ini.geti(k + "_paused", 0) != 0;
        g_back[w].self = pieces(k + "_self");
        g_back[w].chosen = items(k + "_chosen");
        g_back[w].settled = items(k + "_settled");
        g_custom[w].add = pieces(k + "_add");
        g_custom[w].off = items(k + "_off");
    }
}
std::string snapList(const std::vector<metaped::Worn>& v) {
    std::string snap;
    for (const metaped::Worn& x : v)
        snap += (snap.empty() ? "" : ",") + util::fmt("%08X:%08X", x.item, x.cat) +
                (x.keyAt >= 0 ? util::fmt(":%016llX:%08X:%d", (unsigned long long)x.key.lo, x.key.hi, x.key.gender) : std::string());
    return snap;
}
void save() {
    util::Ini ini;
    for (int w = 0; w < 2; ++w) {
        const std::string k = w ? "jason" : "lucia";
        ini.set(k + "_model", g_st[w].model ? util::fmt("%016llX", (unsigned long long)g_st[w].model) : "");
        ini.seti(k + "_look", g_st[w].look);
        ini.seti(k + "_on", g_st[w].on ? 1 : 0);
    }
    ini.seti("keep", g_keep ? 1 : 0);
    ini.seti("match", g_match ? 1 : 0);
    ini.seti("mode", g_mode);
    auto list = [](const std::vector<uint32_t>& v) {
        std::string out;
        for (uint32_t i : v) out += (out.empty() ? "" : ",") + util::fmt("%08X", i);
        return out;
    };
    for (int w = 0; w < 2; ++w) {
        const std::string k = w ? "jason" : "lucia";
        ini.seti(k + "_guard", g_back[w].guard ? 1 : 0);
        ini.set(k + "_donor", list(g_back[w].donor));
        ini.set(k + "_donor_model", g_back[w].donorModel ? util::fmt("%016llX", (unsigned long long)g_back[w].donorModel) : "");
        ini.seti(k + "_donor_look", g_back[w].donorLook);
        ini.set(k + "_base", list(g_back[w].base));
        ini.set(k + "_before", snapList(g_back[w].before));
        ini.seti(k + "_restored", g_back[w].restored ? 1 : 0);
        ini.seti(k + "_paused", g_back[w].paused ? 1 : 0);
        ini.set(k + "_self", snapList(g_back[w].self));
        ini.set(k + "_chosen", list(g_back[w].chosen));
        ini.set(k + "_settled", list(g_back[w].settled));
        ini.set(k + "_add", snapList(g_custom[w].add));
        ini.set(k + "_off", list(g_custom[w].off));
    }
    ini.save(path(), "# KastCity: Wear Their Look (Model Changer). Jason and Lucia each wear a character's look and stay themselves.\n");
}
// 1 Jason, 0 Lucia, -1 neither (a model you became, an NPC you play as).
int who(const Ped& p) {
    if (!game::exists(p)) return -1;
    for (uint32_t h : {kLucia, kJason})
        if (PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(h)) == p) return h == kJason ? 1 : 0;
    return -1;
}
std::string modelLabel(uint64_t model) { return models::prettyName(peds::nameOf(model)); }

// The body each human model is built on, from the game's ped data (tools/re/gen_ped_bodies.py).
struct BodyRow { uint32_t hash; char body; int scale; };
const BodyRow kBodies[] = {
#include "ped_bodies.inc"
};
}  // namespace
char bodyOf(uint64_t model) {
    const models::Model* m = models::find(models::PEDS, model);
    if (!m || m->category.rfind("Animals", 0) == 0) return 0;  // an animal has no human body (crr_..._m_00 isn't a man)
    const uint32_t h = util::joaat(m->name.c_str());
    const BodyRow* end = kBodies + sizeof(kBodies) / sizeof(kBodies[0]);
    const BodyRow* r = std::lower_bound(kBodies, end, h, [](const BodyRow& a, uint32_t v) { return a.hash < v; });
    if (r != end && r->hash == h) return r->body;
    // Not in the game's data of this build: the name's sex part (a_f_y_..., ig_..._m_00), when it has one.
    const std::string n = util::lower(m->name);
    if (n.find("_f_") != std::string::npos) return 'f';
    if (n.find("_m_") != std::string::npos) return 'm';
    return 0;
}
namespace {
// Which lead a body's look fits: 0 Lucia, 1 Jason, -1 either / not known (a child, a model not in the data).
int leadFor(char body) { return body == 'f' || body == 'F' ? 0 : body == 'm' || body == 'M' || body == 'b' ? 1 : -1; }

// Worker fiber: remember the parts that say whose look it is: the head, body and hair pieces the dressing brought that
// weren't on before (clothes aren't among them, so taking clothes off isn't "the game put its look back"). Collected over
// the moments the look takes to land and settle, so a look that lands in steps, or that the game undoes at once, is
// still known by its own pieces.
// Sexyy Red to Cs Mandy, the first read still showed Sexyy Red's pieces and they were taken for Mandy's (her head
// included), so the next check found "the look" off and the put-back had nothing left to watch. Now an outgoing look's
// piece counts only if it's still on once the new look has settled (a piece the two share; the same look again).
void remember(int w, const Ped& p, const std::vector<metaped::Component>& before, const std::vector<uint64_t>& old = {}) {
    auto isOld = [&old](uint64_t d) { return std::find(old.begin(), old.end(), d) != old.end(); };
    auto had = [&before, &isOld](uint64_t d) {
        return !isOld(d) && std::any_of(before.begin(), before.end(), [d](const metaped::Component& c) { return c.def == d; });
    };
    std::vector<uint64_t> got;
    uint64_t head = 0;
    auto collect = [&](const std::vector<metaped::Component>& look) {
        for (const metaped::Component& c : look) {
            if (g_defCat.size() > 2000) g_defCat.clear();
            g_defCat[c.def] = c.cat;
            if ((metaped::bodyPart(c.cat) || metaped::hair(c.cat)) && !had(c.def) && std::find(got.begin(), got.end(), c.def) == got.end()) {
                got.push_back(c.def);
                if (isHeadCat(c.cat) && !head) head = c.def;
            }
        }
    };
    std::vector<metaped::Component> last, now;
    ids(p, &last);
    collect(last);
    for (int i = 0, still = 0; i < 20 && still < 3; ++i) {
        WAIT(200);
        if (!game::exists(p) || !ids(p, &now)) break;
        collect(now);
        still = metaped::differs(last, now) ? 0 : still + 1;
        last = now;
    }
    auto inLast = [&last](uint64_t d) { return std::any_of(last.begin(), last.end(), [d](const metaped::Component& c) { return c.def == d; }); };
    got.erase(std::remove_if(got.begin(), got.end(), [&](uint64_t d) { return isOld(d) && !inLast(d); }), got.end());
    if (head && isOld(head) && !inLast(head)) {  // the outgoing look's head: the new one's, if it brought one
        head = 0;
        for (const metaped::Component& c : last)
            if (isHeadCat(c.cat) && std::find(got.begin(), got.end(), c.def) != got.end()) head = c.def;
    }
    g_expect[w] = got;  // empty: the look matches what they had (nothing to watch; the watcher leaves it be)
    // over the NPC's clothes while most watched pieces were still there, so "more than half" said the look was on.
    g_expectHead[w] = head;
    const bool headNow = !head || std::any_of(last.begin(), last.end(), [head](const metaped::Component& c) { return c.def == head; });
    if (!headNow) util::log("wear look: %s: the look's head %08X came and went again while it landed (the game put theirs back)", whoName(w), uint32_t(head));
}
// Is the look still on? More than half of its head / body / hair pieces are (a piece the two looks share doesn't keep a
// replaced head "on").
bool showing(int w, const Ped& p) {
    if (!g_watching[w]) return false;  // not put on this session yet (a load): put it on
    if (g_expect[w].empty()) return true;  // the look brought no head / body / hair of its own: nothing to tell it by
    std::vector<metaped::Component> now;
    if (!ids(p, &now)) return true;  // can't tell now (loading): don't act
    auto on = [&now](uint64_t d) { return std::any_of(now.begin(), now.end(), [d](const metaped::Component& c) { return c.def == d; }); };
    if (g_expectHead[w] && !on(g_expectHead[w])) return false;  // 0.13.1: their own face back is the look off
    size_t present = 0;
    for (uint64_t d : g_expect[w])
        if (on(d)) ++present;
    return present * 2 > g_expect[w].size();
}
// those categories now. Said at most once a minute per lead.
void sayWhatWent(int w, const Ped& p) {
    static double last[2] = {-1e9, -1e9};
    if (util::now() - last[w] < 60.0) return;
    last[w] = util::now();
    std::vector<metaped::Component> now;
    if (!ids(p, &now)) return;
    std::string gone, inPlace;
    int n = 0;
    std::vector<uint32_t> cats;
    for (uint64_t d : g_expect[w]) {
        if (std::any_of(now.begin(), now.end(), [d](const metaped::Component& c) { return c.def == d; })) continue;
        ++n;
        const auto it = g_defCat.find(d);
        const uint32_t cat = it != g_defCat.end() ? it->second : 0;
        gone += util::fmt(" %s:%08X%s", cat ? metaped::name(cat).c_str() : "?", uint32_t(d), d == g_expectHead[w] ? "(head)" : "");
        if (cat && std::find(cats.begin(), cats.end(), cat) == cats.end()) cats.push_back(cat);
    }
    for (const metaped::Component& c : now)
        if (std::find(cats.begin(), cats.end(), c.cat) != cats.end()) inPlace += util::fmt(" %s:%08X", metaped::name(c.cat).c_str(), uint32_t(c.def));
    util::log("wear look: %s's look came off: %d of %zu watched pieces gone:%s; in their place:%s", whoName(w), n, g_expect[w].size(),
              gone.c_str(), inPlace.empty() ? " nothing" : inPlace.c_str());
}
bool has(const std::vector<uint32_t>& v, uint32_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }
// Every piece on p, by item (and its category). False when it can't be read now (loading, a rebuild).
bool piecesOn(const Ped& p, std::vector<metaped::Worn>* out) {
    out->clear();
    if (!game::exists(p) || !metaped::worn(p, out, nullptr)) return false;
    out->erase(std::remove_if(out->begin(), out->end(), [](const metaped::Worn& x) { return !x.item; }), out->end());
    return !out->empty();
}
std::vector<uint32_t> itemsOf(const std::vector<metaped::Worn>& v, bool bodyOnly = false) {
    std::vector<uint32_t> out;
    for (const metaped::Worn& x : v)
        if ((!bodyOnly || metaped::bodyPart(x.cat)) && !has(out, x.item)) out.push_back(x.item);
    return out;
}
std::string named(const std::vector<metaped::Worn>& v) {
    std::string out;
    for (const metaped::Worn& x : v) out += (out.empty() ? "" : " ") + metaped::name(x.cat) + util::fmt(":%08X", x.item);
    return out.empty() ? "none" : out;
}
// Worker fiber: every piece a hidden ped of `model` wears in look `look` (-1: as the game makes it): made 25 m under you,
// invisible, frozen, without collision, deleted again. The way Saved NPCs learns a model's looks (wardrobe.cpp).
bool hiddenPieces(uint64_t model, int look, std::vector<metaped::Worn>* out) {
    out->clear();
    const Ped me = game::me();
    Vector3 pos = game::coords(me);
    pos.z -= 25.f;
    game::loadModel(model, 6000);
    Ped h;
    const bool made = game::createHelperPed(model, pos, game::heading(me), &h);
    game::releaseModel(model);
    if (!made || !game::exists(h)) { util::log("way back: no hidden ped of 0x%016llX could be made", (unsigned long long)model); return false; }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(h, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(h, FALSE);
    ENTITY::SET_ENTITY_COLLISION(h, FALSE, FALSE, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(h, TRUE);
    game::teleport(h, pos);
    ENTITY::FREEZE_ENTITY_POSITION(h, TRUE);
    std::vector<metaped::Worn> now;
    for (int i = 0; i < 40 && !piecesOn(h, &now); ++i) WAIT(50);  // built a moment after it's made
    bool ok = !now.empty();
    if (ok && look >= 0) {
        const std::vector<uint32_t> before = itemsOf(now);
        std::string why;
        ok = looks::wear(h, look, &why) == looks::Result::Done;
        ENTITY::SET_ENTITY_VISIBLE(h, FALSE);
        // the look lands a frame or two later: wait for the pieces to change (it may be the look it was made in), then hold
        for (const double until = util::now() + 0.75; ok && itemsOf(now) == before && util::now() < until;) { WAIT(0); piecesOn(h, &now); }
        WAIT(100);
        piecesOn(h, &now);
        if (!ok) util::log("way back: look %d of 0x%016llX didn't go on the hidden ped: %s", look, (unsigned long long)model, why.c_str());
    }
    if (ok) *out = now;
    // Deleted only once its build has landed (IS_PED_READY_TO_RENDER, up to 2 s): a ped deleted while the game still builds
    // its look can take the game down with it.
    for (int i = 0; i < 40 && game::exists(h) && !vh::invoke<BOOL>(0x273014C35F437051ull, h); ++i) WAIT(50);
    WAIT(100);
    Ped gone = h;
    game::deleteEntity(gone);
    util::log("way back: the hidden ped of 0x%016llX (look %d) read and deleted", (unsigned long long)model, look);
    return ok && !out->empty();
}
// Worker fiber: what's known for lead w, filled in where it isn't: the worn look's pieces (exact) and their base.
void know(int w, const Ped& p) {
    Back& b = g_back[w];
    const State& st = g_st[w];
    // Each hidden ped is a ped built and deleted (a stall of its own): one that found nothing is asked again after
    const uint64_t lookKey = st.model ^ (uint64_t(uint32_t(st.look) + 1) * 0x9E3779B97F4A7C15ull);
    const double t = util::now();
    if (st.model && (b.donor.empty() || b.donorModel != st.model || b.donorLook != st.look) &&
        (b.donorTried != lookKey || t - b.donorTriedAt > kRetryHidden)) {
        b.donorTried = lookKey;
        b.donorTriedAt = t;
        std::vector<metaped::Worn> v;
        if (hiddenPieces(st.model, st.look, &v)) {
            b.donor = itemsOf(v);
            b.donorModel = st.model;
            b.donorLook = st.look;
            b.cleanSig = 0;  // checked again against the pieces just learned
            util::log("way back: %s's look %d is %zu pieces: %s", modelLabel(st.model).c_str(), st.look, v.size(), named(v).c_str());
            save();
        }
    }
    if (b.base.empty() && t - b.baseTriedAt > kRetryHidden && game::exists(p)) {
        b.baseTriedAt = t;
        std::vector<metaped::Worn> v;
        if (hiddenPieces(game::modelOf(p), -1, &v)) {
            b.base = itemsOf(v, true);
            b.cleanSig = 0;
            util::log("way back: %s's model has %zu body pieces of its own", whoName(w), b.base.size());
            save();
        }
    }
}
const std::vector<uint32_t>& wardrobeOf(int w, bool fresh) {
    Back& b = g_back[w];
    if (fresh || util::now() - b.wardrobeAt > 5.0) {
        b.wardrobe = wardrobe::wornItems(&b.wardrobeOk);
        b.wardrobeAt = util::now();
    }
    return b.wardrobe;
}
// A piece the way back can do something about: clothing, accessories and hair (off by item), and the head and body (a
// fresh build). Tattoos, make-up and skin detail of the categories KastCity has no name for come with the game's dressing
// and a build doesn't change them (diffBefore: "never worth a build"); counted here they sent the guard into rebuilding
bool countable(uint32_t cat) { return metaped::listable(cat) || metaped::bodyPart(cat); }
bool wasBefore(const Back& b, uint32_t item) {
    return std::any_of(b.before.begin(), b.before.end(), [item](const metaped::Worn& y) { return y.item == item; });
}
// The look's pieces among `on` that aren't theirs, before their wardrobe is asked: not their base, not what they wore
// before the look, not chosen since. For the guard (its checks and its own fixes) also only what it can do something
// about (countable) and not what it left alone (settled); your own Restore and Revert still try everything, as before.
void lookPieces(const Back& b, const std::vector<metaped::Worn>& on, std::vector<metaped::Worn>* out, bool guard) {
    out->clear();
    for (const metaped::Worn& x : on)
        if (has(b.donor, x.item) && !has(b.base, x.item) && !has(b.chosen, x.item) && !wasBefore(b, x.item) &&
            !(guard && (!countable(x.cat) || has(b.settled, x.item))))
            out->push_back(x);
}
// What's on p (lead w) that is the look's and not theirs: a piece of the look's that isn't their base, their wardrobe's or
// one they wore before the look went on. -1: nothing known to check by (the look's pieces not read yet), or the
// ped unreadable now; else how many, listed in *left. The wardrobe (a walk of the whole inventory) is only read when
// a piece of the look is there to check against it.
int leftOver(int w, const Ped& p, std::vector<metaped::Worn>* left, bool freshWardrobe = false, bool guard = false) {
    left->clear();
    const Back& b = g_back[w];
    if (b.donor.empty()) return -1;  // (an exact list from a hidden ped, or one Restore worked out for itself just now)
    std::vector<metaped::Worn> on;
    if (!piecesOn(p, &on)) return -1;
    lookPieces(b, on, left, guard);
    if (left->empty()) return 0;
    const std::vector<uint32_t>& mine = wardrobeOf(w, freshWardrobe);
    left->erase(std::remove_if(left->begin(), left->end(), [&mine](const metaped::Worn& x) { return has(mine, x.item); }), left->end());
    return int(left->size());
}
bool g_byPiece = false;   // the way back put on or took off a piece by itself (0.13.1: then the look is built again whole)
// Worker fiber: the look's pieces off lead w (on p): clothes, accessories and hair one by one, by item. False when a piece
// of the look's head or body is among them (it can't just come off: they need building again).
bool takeOffPieces(int w, const Ped& p, const std::vector<metaped::Worn>& left) {
    bool body = false;
    for (const metaped::Worn& x : left) {
        if (metaped::bodyPart(x.cat)) { body = true; continue; }
        std::string why;
        if (!metaped::removeItem(p, x.item, &why))
            util::log("way back: %s: %s:%08X wouldn't come off: %s", whoName(w), metaped::name(x.cat).c_str(), x.item, why.c_str());
        else g_byPiece = true;
    }
    return !body;
}
// How lead w (on p) differs from what they wore before their first look (g_back[w].before): pieces to take off (not worn
// then: clothes, accessories, hair), pieces to put back (worn then), and head or body pieces that differ (those only a
// fresh build can change). False when the ped can't be read now.
// body: a head or body piece differs (a fresh build's job); other: a piece of a category with no name differs (tattoos,
// makeup, skin detail: the game's dressing brings them, a build doesn't change them, and they're never worth a build).
// missingBody: body parts a build doesn't decide (nails, eyes, teeth, lashes, colouring) worn then and not now: put back
// by their key like clothes. A nail job applied with KastCity isn't in the story record, so no build ever gives it back:
// counted as "the head or body differs" it failed every Restore and sent the guard into rebuilding the lead every half
// second, every session (#116, nathanielpj90-ctrl: 15 fps and 675 hitches). One of those on them that isn't what they
// wore is the build's (their record's): never worth a build either, unless it's the look's own (`b`: its pieces, less
// the ones every ped of their model has).
struct Diff {
    std::vector<metaped::Worn> extra, missing, missingBody;
    bool body = false, other = false;
    bool kept = false;  // a body part the build gave them stays (it's the build's, or theirs wouldn't go back on): never redressed for
    bool empty() const { return extra.empty() && missing.empty() && missingBody.empty() && !body && !other; }
};
bool diffBefore(const std::vector<metaped::Worn>& want, const Ped& p, Diff* d, const Back* b = nullptr) {
    *d = Diff{};
    std::vector<metaped::Worn> on;
    if (!piecesOn(p, &on)) return false;
    auto in = [](const std::vector<metaped::Worn>& v, uint32_t item) { return std::any_of(v.begin(), v.end(), [item](const metaped::Worn& x) { return x.item == item; }); };
    // A piece of a category that isn't clothing, an accessory or hair (the body, and the categories KastCity has no name
    // for: tattoos, makeup, skin detail) comes with the build and the game's dressing, not one by one: in game
    // (2026-12-11) eight of them "didn't go back on" by key, 4 s of loads, and the next dressing brought them all.
    for (const metaped::Worn& x : on) {
        if (in(want, x.item)) continue;
        if (metaped::buildPart(x.cat)) d->body = true;
        else if (metaped::bodyPart(x.cat)) (b && has(b->donor, x.item) && !has(b->base, x.item) ? d->body : d->kept) = true;  // the look's: a build takes it
        else if (!metaped::listable(x.cat)) d->other = true;
        else d->extra.push_back(x);
    }
    for (const metaped::Worn& x : want) {
        if (in(on, x.item)) continue;
        if (metaped::buildPart(x.cat)) d->body = true;
        else if (metaped::bodyPart(x.cat)) d->missingBody.push_back(x);
        else if (!metaped::listable(x.cat)) d->other = true;
        else d->missing.push_back(x);
    }
    return true;
}
// Worker fiber: lead w (on p) made to wear exactly what they wore before their first look, piece by piece: extra pieces
// off by item, missing ones back on by their own key (loaded first). True when only the head or body (if anything)
// still differs; *d says what's left.
bool g_saidKept = false;  // said once per way back (each dressing checks again)
bool exact(int w, const std::vector<metaped::Worn>& want, const Ped& p, Diff* d) {
    // A piece that didn't go on isn't tried again (each try waits for its files). One that went on and was then replaced
    // that one came off in the next pass, and his own was never put back: he was left without a shirt.
    std::vector<uint32_t> tried;
    const Back* look = &g_back[w];
    auto untried = [&tried](std::vector<metaped::Worn>& v) {
        v.erase(std::remove_if(v.begin(), v.end(), [&tried](const metaped::Worn& x) { return std::find(tried.begin(), tried.end(), x.item) != tried.end(); }),
                v.end());
    };
    std::vector<uint32_t> offLast;  // what the last pass took off
    bool keptHere = false;
    for (int pass = 1; pass <= 3; ++pass) {
        if (!diffBefore(want, p, d, look)) return false;
        untried(d->missing);
        untried(d->missingBody);
        if (d->extra.empty() && d->missing.empty() && d->missingBody.empty()) break;
        util::log("way back: %s against what they wore (pass %d): off %s; back on %s%s%s", whoName(w), pass,
                  named(d->extra).c_str(), named(d->missing).c_str(), d->missingBody.empty() ? "" : "; body parts back on ",
                  d->missingBody.empty() ? "" : named(d->missingBody).c_str());
        for (const metaped::Worn& x : d->extra) metaped::removeItem(p, x.item, nullptr);
        if (!d->extra.empty()) g_byPiece = true;
        // (a story outfit: the necklace and top that wouldn't come off in "Can't remove Lucia's clothes"). Written, in
        // this frame, without them, there's nothing to fill them from (wardrobe.cpp, keepOffForGood).
        const bool again = std::any_of(d->extra.begin(), d->extra.end(), [&offLast](const metaped::Worn& x) { return has(offLast, x.item); });
        if (again && !keptHere) {
            std::string why;
            keptHere = true;
            const bool kept = wardrobe::keepInSave(p, w == 1 ? kJason : kLucia, &why);
            util::log("way back: %s: the game put %s back after it came off (the outfit it keeps for them): %s", whoName(w), named(d->extra).c_str(),
                      kept ? "kept outfit written without them" : ("kept outfit not written: " + why).c_str());
        }
        offLast = itemsOf(d->extra);
        std::vector<metaped::Worn> back = d->missing;
        back.insert(back.end(), d->missingBody.begin(), d->missingBody.end());
        for (const metaped::Worn& x : back) {
            metaped::PieceKey k = x.key;
            if (x.keyAt < 0 && !metaped::pieceKey(p, x.item, &k)) {
                tried.push_back(x.item);
                util::log("way back: %s:%08X has no key for this body: it can't go back on by itself", metaped::name(x.cat).c_str(), x.item);
                continue;
            }
            for (int i = 0; i < 40 && metaped::pieceLoaded(k) == 0; ++i) {
                if (i % 10 == 0) metaped::requestPiece(k, nullptr);
                WAIT(50);
            }
            if (!metaped::wearPiece(p, k)) {
                tried.push_back(x.item);
                util::log("way back: %s:%08X didn't go back on", metaped::name(x.cat).c_str(), x.item);
            } else {
                g_byPiece = true;
            }
        }
        WAIT(300);
    }
    // Only clothing, accessories and hair count against the result: a head or body differing is d->body (a fresh build's
    // job). A body part they wore that wouldn't go back on (not in their story record, and no key for it on this body) is
    // left as the build made it, and said: no build gives it back, so it never fails the way back.
    if (!diffBefore(want, p, d, look)) return false;
    d->missing.erase(std::remove_if(d->missing.begin(), d->missing.end(),
                                    [](const metaped::Worn& x) { return !(metaped::listable(x.cat) || metaped::hair(x.cat)); }),
                     d->missing.end());
    if (!d->missingBody.empty()) {
        if (!g_saidKept)
            util::log("way back: %s: %s didn't go back on and no build brings them (not in their story record): left as built",
                      whoName(w), named(d->missingBody).c_str());
        g_saidKept = true;
        d->missingBody.clear();
        d->kept = true;
    }
    return d->extra.empty() && d->missing.empty();
}

// the game's outfit (shorts), and his body showed through them. The game decides what of the body its clothes hide only
// when it builds a whole look (the same as clothes on a look, wearlook::bake), so after the way back puts pieces on or
// off by itself, the lead is built again as a whole from what they wear (metaped::rebuild), and anything the build drops
// goes back on by its key. Worker fiber.
void buildWhole(int w, const Ped& p, const std::vector<metaped::Worn>& target) {
    std::vector<metaped::Worn> before, after;
    std::vector<metaped::Component> pre, now;
    if (!piecesOn(p, &before) || !metaped::look(p, &pre, nullptr)) return;
    std::string why;
    if (!metaped::rebuild(p, &why)) return util::log("way back: %s not built again as a whole: %s", whoName(w), why.c_str());
    const double t0 = util::now();
    for (int still = 0; still < 4 && util::now() - t0 < 4.0;) {  // the build lands a moment later, then the look is still for 0.6 s
        WAIT(150);
        if (!game::exists(p) || !metaped::look(p, &now, nullptr)) continue;
        still = metaped::differs(pre, now) || util::now() - t0 < 0.3 ? 0 : still + 1;
        pre = now;
    }
    if (!piecesOn(p, &after)) return;
    std::vector<metaped::Worn> gone;
    for (const metaped::Worn& x : before)
        if (std::none_of(after.begin(), after.end(), [&x](const metaped::Worn& y) { return y.item == x.item; })) gone.push_back(x);
    util::log("way back: %s built again as a whole after pieces changed one by one: %zu pieces before, %zu after%s%s", whoName(w), before.size(),
              after.size(), gone.empty() ? "" : "; dropped ", gone.empty() ? "" : named(gone).c_str());
    if (!gone.empty() && !target.empty()) {
        Diff d;
        exact(w, target, p, &d);  // what the build dropped, back on by its key
    }
}

// Worker fiber: lead w exactly as before their look, nothing of it left and nothing added. The game's held outfit
// cleared, built afresh from their story record (`rebuild`), dressed from their wardrobe; then piece by piece:
//   - what they wore before their first look known (g_back[w].before, taken when it went on): exactly that, every piece
//     (extra off, missing back on), and a fresh build again if the head or body differs;
//   - not known (a look worn before this build): every piece of the look (read off a hidden ped) that isn't their base
//     or their wardrobe's comes off.
// Then watched `watchSeconds` (the game can put pieces back). True when it holds; what they wear is kept as them.
// `toTarget` false (an outfit goes on next): only the look comes off; what they wore before isn't put back.
bool restoreLead(int w, Ped p, bool rebuild, double watchSeconds, const char* why, bool toTarget = true) {
    struct NotKept { NotKept() { wardrobe::recordHeld(false); } ~NotKept() { wardrobe::recordHeld(true); } } notKept;
    g_rebuildRefused = false;
    g_saidKept = false;
    g_byPiece = false;
    know(w, p);
    Back& b = g_back[w];
    std::vector<metaped::Worn> now, left;
    piecesOn(p, &now);
    util::log("way back: %s (%s): on them now: %s", whoName(w), why, named(now).c_str());
    // What they're put back in, piece for piece: what they wore before their first look (Restore); else, when they're built
    // afresh (which drops what the wardrobe doesn't hold), what they wore when last seen without the look. A guard
    // put-back that needs no fresh build only takes the look's pieces off: what else they wear now is theirs.
    const bool first = !b.before.empty() && !b.restored;
    std::vector<metaped::Worn> target = !toTarget ? std::vector<metaped::Worn>{} : first ? b.before : rebuild ? b.self : std::vector<metaped::Worn>{};
    // never a piece the guard left alone (it's the look's): an earlier build could have kept one as them
    target.erase(std::remove_if(target.begin(), target.end(), [&b](const metaped::Worn& x) { return has(b.settled, x.item); }), target.end());
    if (!target.empty()) util::log("way back: %s %s: %s", whoName(w), first ? "before the look" : "as last seen without the look", named(target).c_str());
    // The look's pieces couldn't be read off a hidden ped: worked out here, for this Restore only (never kept: a guess
    // could take a piece of theirs for the look's). What's on them that the target doesn't have, or failing that, what
    // isn't their wardrobe's or base.
    const bool guessed = b.donor.empty();
    if (guessed) {
        const std::vector<uint32_t>& mine = wardrobeOf(w, true);
        for (const metaped::Worn& x : now) {
            const bool theirs = !target.empty() ? std::any_of(target.begin(), target.end(), [&x](const metaped::Worn& y) { return y.item == x.item; })
                                                : has(mine, x.item) || has(b.base, x.item);
            if (!theirs && !has(b.donor, x.item)) b.donor.push_back(x.item);
        }
        util::log("way back: the look's pieces worked out from what's on them (no hidden ped): %s", named(now).c_str());
    }
    struct Forget { Back& b; bool on; ~Forget() { if (on) { b.donor.clear(); b.donorModel = 0; b.donorLook = -1; } } } forget{b, guessed};
    const uint32_t lead = w ? kJason : kLucia;
    const bool guard = std::string(why) == "the guard";  // the guard's own put-backs: one build (it comes again if needed)
    auto clean = [&](Diff* d) {  // true when nothing of the look is on them and (with a target) they wear exactly that
        p = game::me();
        if (!target.empty()) return exact(w, target, p, d) && !d->body;
        int n = leftOver(w, p, &left, true, guard);
        for (int pass = 0; pass < 3 && n > 0; ++pass) {
            if (!takeOffPieces(w, p, left)) break;
            WAIT(400);
            n = leftOver(w, p, &left, false, guard);
        }
        d->body = n > 0;
        d->extra = left;
        return n == 0;
    };
    Diff d;
    bool ok = false;
    // One fresh build, then dressing in place: the game can give the new ped the outfit it composed for the look a moment
    // later (in game, 2026-12-11: override 51181400 after each build, the head or body of the look with it), so the
    // outfit it holds is cleared and they're dressed from their wardrobe again, in place (no second build, nothing seen),
    // up to three times. A second build only when that doesn't do it.
    for (int round = 1; round <= (guard ? 1 : 2) && !ok; ++round) {
        wardrobe::clearHeldOutfit();  // the outfit the game holds for them (it can hold the look): kept for Restore Story Outfit
        if (rebuild) {
            const bool rebuilt = game::rebuildStoryCharacter(lead);
            util::log("way back: %s built afresh from their story record: %s", whoName(w), rebuilt ? "ok" : "FAILED");
            if (!rebuilt) { g_rebuildRefused = true; break; }  // another try would build them again from wherever this one left control
        }
        for (int dress = 1; dress <= (guard ? 2 : 3) && !ok; ++dress) {
            WAIT(dress == 1 ? 150 : 300);
            wardrobe::clearHeldOutfit();
            const bool dressed = wardrobe::dressFromWardrobe(false);
            WAIT(250);
            ok = clean(&d);
            util::log("way back: %s, build %d, dressing %d (wardrobe %s): %s", whoName(w), round, dress, dressed ? "dressed" : "not dressed",
                      ok ? (d.other ? "clean but for tattoos, makeup or skin detail" : d.kept ? "clean but for body parts the build gives them" : "clean")
                         : (d.body ? "the head or body differs" : ("left: " + named(d.extra) + "; missing: " + named(d.missing)).c_str()));
            if (ok && d.other && dress < (guard ? 2 : 3)) { ok = false; continue; }  // those come with the next dressing
            if (!ok && !d.body) break;  // clothes the game won't change: dressing again won't either
        }
        if (toTarget && !rebuild && target.empty()) target = b.self;  // built afresh from now on: back to them as last seen clean
        if (!ok && !d.body && rebuild) break;  // only clothes differ after a fresh build: a second one gives the same
        rebuild = true;  // a further round builds them afresh
    }
    // Watch: the game can put pieces back a moment later (the "flash").
    for (double t = 0; ok && t < watchSeconds; t += 0.5) {
        WAIT(500);
        if (who(game::me()) != w) return true;  // a switch or a cutscene took control: the guard carries on
        Diff now2;
        const bool off = !target.empty() ? (diffBefore(target, game::me(), &now2, &b) && (now2.body || !now2.extra.empty() || !now2.missing.empty())) : leftOver(w, game::me(), &left, false, guard) > 0;
        if (off) {
            util::log("way back: the game changed %s again after %.1f s: %s", whoName(w), t + 0.5,
                      !target.empty() ? ("off " + named(now2.extra) + "; back on " + named(now2.missing) + (now2.body ? "; head or body" : "")).c_str() : named(left).c_str());
            ok = clean(&d);
            for (int again = 0; again < 2 && !ok && d.body; ++again) {  // a head or body of the look's again: dressed in place
                wardrobe::clearHeldOutfit();
                wardrobe::dressFromWardrobe(false);
                WAIT(300);
                ok = clean(&d);
            }
            if (!ok && d.body) {  // still: one more fresh build
                wardrobe::clearHeldOutfit();
                game::rebuildStoryCharacter(lead);
                wardrobe::dressFromWardrobe(false);
                WAIT(300);
                ok = clean(&d);
            }
        }
    }
    if (g_byPiece && !d.body && who(game::me()) == w) buildWhole(w, game::me(), target);  // 0.13.1: the body hidden under them again
    if (ok && failsafe::health(game::me(), w) == 0) {  // 0.12.0 (#149): "clean" with no head or body: repaired, never kept so
        util::log("way back: %s has no head or body after the way back: the failsafe repairs them", whoName(w));
        failsafe::repair(w, game::me());
        ok = failsafe::health(game::me(), w) != 0;
    }
    piecesOn(game::me(), &now);
    if (!ok) {
        util::log("way back: %s isn't back as they were: %s; they wear %s", whoName(w),
                  d.body ? "the head or body differs" : ("left: " + named(d.extra) + "; missing: " + named(d.missing)).c_str(), named(now).c_str());
        return false;
    }
    b.self = now;
    b.self.erase(std::remove_if(b.self.begin(), b.self.end(), [&b](const metaped::Worn& x) { return has(b.settled, x.item); }), b.self.end());
    b.selfDirty = false;
    save();
    util::log("way back: %s is back exactly as %s: they wear %s", whoName(w), !target.empty() ? "they were" : "they are without the look's pieces",
              named(now).c_str());
    wardrobe::keepInSave(game::me(), w == 1 ? kJason : kLucia);
    return true;
}

// Your changes to the look still on p: a piece put on that's gone again (another one took its place) isn't put back.
void pruneCustom(int w, const Ped& p) {
    std::vector<metaped::Worn> on;
    if (!piecesOn(p, &on)) return;
    Custom& c = g_custom[w];
    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [&on](const metaped::Worn& x) {
                    return std::none_of(on.begin(), on.end(), [&x](const metaped::Worn& y) { return y.item == x.item || y.item == uint32_t(x.key.lo); });
                }), c.add.end());
}
// when a piece is added to it or taken off, so a change to a look's clothes left the body built for the old ones (in game,
// 16 Dec: hoodies over Sexyy Red's look, parts of her body invisible). So after the change the look is built again as a whole
// from everything the ped wears now (metaped::rebuild: the game's own copy of the ped, its own build), and the result is
// checked: every piece that was on is still on, and the head is. The watched head / body / hair pieces of the look are
// known again by their categories (a build makes new ones). False when it didn't hold (why says).
bool bakeInner(int w, const Ped& p, std::string* why) {
    std::vector<metaped::Worn> before, after;
    if (!piecesOn(p, &before)) { if (why) *why = "what the ped wears can't be read now"; return false; }
    std::vector<metaped::Component> pre, now, last;
    if (!metaped::look(p, &pre, nullptr)) { if (why) *why = "its look can't be read now"; return false; }
    std::vector<uint32_t> cats;  // the categories of the look's watched pieces
    {
        std::vector<metaped::Component> preIds;
        ids(p, &preIds);
        for (uint64_t d : g_expect[w])
            for (const metaped::Component& c : preIds)
                if (c.def == d && !has(cats, c.cat)) cats.push_back(c.cat);
    }
    auto quiet = [&](int polls) {  // the look unchanged for 0.6 s
        std::vector<metaped::Component> a, b;
        if (!metaped::look(p, &a, nullptr)) return false;
        for (int i = 0, still = 0; i < polls; ++i) {
            WAIT(150);
            if (!game::exists(p) || !metaped::look(p, &b, nullptr)) return false;
            still = metaped::differs(a, b) ? 0 : still + 1;
            a = b;
            if (still >= 4) return true;
        }
        return false;
    };
    quiet(20);  // the change that was just made has landed
    if (!metaped::rebuild(p, why)) return false;
    const double t0 = util::now();
    for (int i = 0; i < 40 && util::now() - t0 < 3.0; ++i) {  // it lands a moment later
        WAIT(100);
        if (!game::exists(p) || !metaped::look(p, &now, nullptr)) continue;
        if (metaped::differs(pre, now) && util::now() - t0 > 0.3) break;
    }
    quiet(20);
    if (!game::exists(p) || !metaped::look(p, &now, nullptr) || !piecesOn(p, &after)) { if (why) *why = "its look can't be read after the build"; return false; }
    std::string gone;
    for (const metaped::Worn& x : before)
        if (std::none_of(after.begin(), after.end(), [&x](const metaped::Worn& y) { return y.item == x.item; })) gone += util::fmt(" %08X", x.item);
    const bool head = std::any_of(now.begin(), now.end(), [](const metaped::Component& c) { return c.cat == 0x378AD10Cu || c.cat == 0xC43CD230u || c.cat == 0x61326BC9u; });
    util::log("wear look: %s: the look built again as a whole: %zu pieces before, %zu after, %zu -> %zu components%s%s", whoName(w), before.size(), after.size(),
              pre.size(), now.size(), gone.empty() ? "" : ", gone:", gone.c_str());
    if (!gone.empty() || !head) {
        if (why) *why = gone.empty() ? "the build left the look without a head" : "the build dropped pieces of the look";
        return false;
    }
    std::vector<metaped::Component> nowIds;
    if (ids(p, &nowIds)) now = nowIds;  // watched by what they are, not where (see ids)
    g_expect[w].clear();
    g_expectHead[w] = 0;
    for (const metaped::Component& c : now) {
        g_defCat[c.def] = c.cat;
        if (isHeadCat(c.cat) && has(cats, c.cat)) g_expectHead[w] = c.def;
    }
    for (const metaped::Component& c : now)
        if ((metaped::bodyPart(c.cat) || metaped::hair(c.cat)) && has(cats, c.cat) && std::find(g_expect[w].begin(), g_expect[w].end(), c.def) == g_expect[w].end())
            g_expect[w].push_back(c.def);
    return true;
}
bool coversAny(const Custom& c) {
    return std::any_of(c.add.begin(), c.add.end(), [](const metaped::Worn& x) { return x.cat && metaped::covers(x.cat); });
}
// A change the build couldn't hold: the look goes back as the game makes it, with what doesn't cover the body kept.
void dropClothes(int w) {
    Custom& c = g_custom[w];
    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [](const metaped::Worn& x) { return x.cat && metaped::covers(x.cat); }), c.add.end());
    c.off.clear();
}
// Worker fiber: put character w's look on p. quiet: the watcher's put-backs (logged, not announced).
// wardrobe, while a look is on. The game dresses the lead in their own outfit for it, with the piece picked, and the look
// went back on without it. Now, each time the game has dressed the lead (just before the look goes back on), what they
// wear is compared with what the game dressed them in the last time: a piece that's new is the one picked, and becomes a
// change to the look (as if put on in KastCity's Wardrobe: back on with it, kept in wear_look.ini); one of yours that the
// game's dressing no longer has was taken off (the wheel's "none"), and comes off the look. A piece the look itself left
// on (a dressing that only put the head back) is never taken for one picked. Not during a mission (its outfit isn't a
// choice), and not when many pieces changed at once (a whole outfit the game put on: a scripted one).
std::vector<metaped::Worn> g_gameDress[2], g_lookDress[2];
bool g_gameDressSeen[2] = {false, false};
constexpr size_t kCarryMost = 6;
std::vector<metaped::Worn> listableOn(const Ped& p) {
    std::vector<metaped::Worn> v;
    if (!piecesOn(p, &v)) return {};
    v.erase(std::remove_if(v.begin(), v.end(), [](const metaped::Worn& x) { return metaped::bodyPart(x.cat) || metaped::hair(x.cat) || !metaped::listable(x.cat); }), v.end());  // the look's hair is how it's known
    return v;
}
bool hasItem(const std::vector<metaped::Worn>& v, uint32_t item) {
    return std::any_of(v.begin(), v.end(), [item](const metaped::Worn& x) { return x.item == item; });
}
void carryOver(int w, const Ped& p, bool redressed) {
    const std::vector<metaped::Worn> now = listableOn(p);
    if (now.empty()) return;  // can't be read now: nothing learned, nothing changed
    if (redressed && g_gameDressSeen[w]) {
        std::vector<metaped::Worn> added, gone;
        for (const metaped::Worn& x : now)
            if (!hasItem(g_gameDress[w], x.item) && !hasItem(g_lookDress[w], x.item)) added.push_back(x);
        for (const metaped::Worn& x : g_gameDress[w])
            if (!hasItem(now, x.item)) gone.push_back(x);
        Custom& c = g_custom[w];
        // only one of yours can be taken off this way: a piece of your changes
        gone.erase(std::remove_if(gone.begin(), gone.end(), [&c](const metaped::Worn& x) { return !hasItem(c.add, x.item); }), gone.end());
        if (!added.empty() || !gone.empty()) {
            if (weatherfix::missionNow() == 1 || added.size() + gone.size() > kCarryMost) {
                util::log("wear look: the game dressed %s with %zu pieces changed (%s): %s, not taken as picked", whoName(w), added.size() + gone.size(),
                          named(added).c_str(), weatherfix::missionNow() == 1 ? "a mission" : "a whole outfit");
            } else {
                for (const metaped::Worn& x : gone)
                    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [&x](const metaped::Worn& y) { return y.item == x.item; }), c.add.end());
                for (const metaped::Worn& x : added) {
                    // a new one of a kind takes the place of yours (a mask for a mask)
                    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [&x](const metaped::Worn& y) { return y.cat == x.cat || y.item == x.item; }), c.add.end());
                    c.off.erase(std::remove(c.off.begin(), c.off.end(), x.item), c.off.end());
                    c.add.push_back(x);
                }
                save();
                util::log("wear look: %s: picked in the game (weapon wheel or wardrobe): on %s; off %s: kept with %s's look", whoName(w),
                          named(added).c_str(), named(gone).c_str(), modelLabel(g_st[w].model).c_str());
            }
        }
    }
    g_gameDress[w] = now;
    g_gameDressSeen[w] = true;
}

bool apply(int w, const Ped& p, bool quiet) {
    g_applying = true;
    std::string why;
    const State st = g_st[w];
    // What they wore before, so the pieces the look shares with it aren't watched. Not when a look of theirs is already on
    // (another outfit of the same character, Wear Again): every piece is then the look's.
    std::vector<metaped::Component> before;
    const bool own = !g_watching[w] || !showing(w, p);  // the game dressed them (or the look isn't on yet)
    const std::vector<uint64_t> old = own ? std::vector<uint64_t>{} : g_expect[w];  // another look on now (a switch)
    ids(p, &before);
    if (own) carryOver(w, p, quiet && g_watching[w]);  // 0.13.1 (#238): what was picked in the game, kept with the look
    const looks::Result r = looks::wearFrom(p, st.model, st.look, &why);
    g_lastApply = util::now();
    if (r == looks::Result::Done) {
        remember(w, p, before, old);
        const Custom& c = g_custom[w];
        std::vector<metaped::Component> pre;
        ids(p, &pre);
        int changed = wardrobe::dressOverLook(p, c.add, c.off);
        if (!c.add.empty() || !c.off.empty())
            util::log("wear look: %s's changes to the look on again: %zu put on, %zu taken off, %d done", whoName(w), c.add.size(), c.off.size(), changed);
        if (changed) {
            // The look's head / body / hair pieces your changes took the place of (a hat over the hair) aren't "the game
            // put its own look back". Only a few can be: when more went (in game, 16 Dec: 17 of 27, Lucia's own face back
            // on Sexyy Red's look), the game filled their places from the lead's own record; the look goes on again,
            // with what you put on over it but nothing taken off it.
            std::vector<metaped::Component> post;
            if (ids(p, &post)) {
                auto in = [](const std::vector<metaped::Component>& v, uint64_t d) {
                    return std::any_of(v.begin(), v.end(), [d](const metaped::Component& x) { return x.def == d; });
                };
                std::vector<uint64_t> gone;
                bool head = false;  // a head never goes with a change of yours (a hat, a mask go over it)
                for (uint64_t d : g_expect[w])
                    if (in(pre, d) && !in(post, d)) {
                        gone.push_back(d);
                        for (const metaped::Component& x : pre)
                            if (x.def == d && (x.cat == 0x378AD10Cu || x.cat == 0xC43CD230u || x.cat == 0x61326BC9u)) head = true;
                    }
                if (gone.size() <= 2 && !head) {
                    g_expect[w].erase(std::remove_if(g_expect[w].begin(), g_expect[w].end(), [&gone](uint64_t d) {
                                          return std::find(gone.begin(), gone.end(), d) != gone.end();
                                      }), g_expect[w].end());
                } else {
                    util::log("wear look: %s: %zu of the look's head, body and hair pieces went with your changes (the game filled them "
                              "from their own record): the look on again, with nothing taken off it", whoName(w), gone.size());
                    looks::wearFrom(p, st.model, st.look, &why);
                    changed = wardrobe::dressOverLook(p, c.add, {});
                }
            }
        }
        if (coversAny(g_custom[w]) || !g_custom[w].off.empty()) {
            std::string bw;
            if (!bakeInner(w, p, &bw)) {
                util::log("wear look: %s: the look wouldn't build with your clothes (%s): the look as the game makes it, clothes dropped", whoName(w), bw.c_str());
                dropClothes(w);
                looks::wearFrom(p, st.model, st.look, &why);
                wardrobe::dressOverLook(p, g_custom[w].add, {});
                save();
                util::notify("%s", i18n::tr("Wear Their Look: these clothes can't be built into this look. The look is back as it was (accessories and hair are kept)").c_str());
            }
        }
        g_back[w].guard = true;  // the look's own pieces are read when it's taken off (know)
        g_back[w].paused = false;
        save();
        g_lookDress[w] = listableOn(p);  // what the look left on (never taken for a piece picked in the game)
        g_watching[w] = true;
        g_applying = false;
        util::log("wear look: %s in %s's look %d (%zu head/body/hair pieces kept watch on, %s)%s", whoName(w), modelLabel(st.model).c_str(), st.look,
                  g_expect[w].size(), g_expectHead[w] ? util::fmt("its head %08X", uint32_t(g_expectHead[w])).c_str() : "no head of its own",
                  quiet ? ", put back" : "");
        return true;
    }
    g_applying = false;
    util::log("wear look: %s in %s's look %d: %s (%s)", whoName(w), modelLabel(st.model).c_str(), st.look, looks::text(r), why.c_str());
    if (!quiet) util::notify(i18n::tr("Wear Their Look: %s's look didn't go on: %s").c_str(), modelLabel(st.model).c_str(), i18n::tr(why).c_str());
    return false;
}
}  // namespace

int* mode() { load(); return &g_mode; }
bool* keep() { load(); return &g_keep; }
bool* match() { load(); return &g_match; }
void saveSettings() { save(); }

bool active() {
    load();
    const int w = who(game::me());
    return w >= 0 && g_st[w].on;
}
std::string status() {
    load();
    const int w = who(game::basePed());
    if (w < 0) return i18n::tr("-");
    if (!g_st[w].on) return util::fmt(i18n::tr("%s as themselves").c_str(), i18n::tr(whoName(w)).c_str());
    return util::fmt(i18n::tr("%s as %s").c_str(), i18n::tr(whoName(w)).c_str(), modelLabel(g_st[w].model).c_str()) +
           (g_paused[w] ? " " + i18n::tr("(paused)") : std::string());
}
uint64_t model() { load(); const int w = who(game::basePed()); return w >= 0 && g_st[w].on ? g_st[w].model : 0; }
int look() { load(); const int w = who(game::basePed()); return w >= 0 ? g_st[w].look : 0; }

// Wear look `index` of `model` (worker fiber). Called with you as anyone: a model you became is left first (you go back
// to your story character, then wear the look). False: the model has no look to wear, or it's not a person (the caller
// then becomes the model instead, and says why).
int start(uint64_t model, int index, std::string* why) {
    load();
    failsafe::beforeChange("Wear Their Look");  // 0.12.0: the lead's restore point, before their first change of the session
    if (game::transformed() && !game::restoreOriginal()) { if (why) *why = i18n::tr("couldn't go back to your story character first"); return 0; }
    Ped me = game::me();
    int w = who(me);
    if (w < 0) { if (why) *why = i18n::tr("you aren't Jason or Lucia right now"); return 0; }
    std::string lw;
    const int n = looks::countOf(me, model, &lw);
    if (n <= 0) { if (why) *why = n < 0 ? lw : i18n::tr("it has no look of its own in the game's outfit data"); return 0; }

    // Match Body: the lead whose body the look was made for wears it.
    const char body = bodyOf(model);
    const int fits = leadFor(body);
    bool switched = false;
    const int wasLead = w;  // who you were before Match Body swapped you (Revert and Restore Original Character swap back)
    if (g_match && fits >= 0 && fits != w) {
        std::string sw;
        if (!game::switchLead(fits == 1, &sw)) {
            util::notify(i18n::tr("%s's look is made for %s's body, and KastCity couldn't switch you to %s: %s. Try again on foot "
                                  "in free roam, or turn Match Body off (Model Changer > Wear Their Look) to wear it as %s").c_str(),
                         modelLabel(model).c_str(), i18n::tr(whoName(fits)).c_str(), i18n::tr(whoName(fits)).c_str(), sw.c_str(), i18n::tr(whoName(w)).c_str());
            return -1;
        }
        switched = true;
        me = game::me();
        w = who(me);
        if (w != fits) { util::notify("%s", i18n::tr("The character switch didn't finish: pick the character again").c_str()); return -1; }
        game::noteSwap(wasLead);  // 0.12.0: remembered, so it can be undone (a save made now loads you as the other lead)
    }

    // What they wear now, before their first look: Restore puts exactly this back. Not taken while a look (or a piece of
    // the last one) is on them: a second look keeps the snapshot of the first.
    if (!g_st[w].on) {
        std::vector<metaped::Worn> now, left;
        if (piecesOn(me, &now) && (g_back[w].donor.empty() || leftOver(w, me, &left, true) == 0)) {
            g_back[w].before = now;
            g_back[w].restored = false;
            g_back[w].chosen.clear();  // `before` holds what's theirs now
            util::log("way back: %s before the look: %s", whoName(w), named(now).c_str());
        }
    }
    const State before = g_st[w];
    g_st[w] = {model, std::max(0, std::min(index, n - 1)), true};
    const bool sameLook = before.model == model && before.look == g_st[w].look;
    const Custom keptCustom = g_custom[w];
    if (!sameLook) g_custom[w] = Custom{};  // 0.13.1: your changes were to the last look
    g_paused[w] = false;
    g_winCount = 0;
    if (!apply(w, me, false)) {
        g_st[w] = before;
        g_custom[w] = keptCustom;
        if (switched) {  // you're the other lead now: say so, and don't become the model instead
            util::notify(i18n::tr("You're %s now, but the game didn't put %s's look on: try again").c_str(), i18n::tr(whoName(w)).c_str(), modelLabel(model).c_str());
            return -1;
        }
        if (why) *why = i18n::tr("the game didn't put the look on");
        return 0;
    }
    // A new look: what the guard learned to leave alone was about the last one.
    g_back[w].settled.clear();
    g_back[w].lastFixed.clear();
    g_back[w].sameAgain = 0;
    g_back[w].cleanSig = 0;
    save();
    if (switched) {
        util::notify(i18n::tr("Switched to %s: %s's look is made for %s's body").c_str(), i18n::tr(whoName(w)).c_str(), modelLabel(model).c_str(), i18n::tr(whoName(w)).c_str());
        if (game::swappedFrom() == wasLead)
            util::notify(i18n::tr("Revert to Yourself or Restore Original Character switches you back to %s. Swap back before saving if this part of the story is %s's").c_str(),
                         i18n::tr(whoName(wasLead)).c_str(), i18n::tr(whoName(wasLead)).c_str());
    }
    util::notify(i18n::tr("%s now looks like %s (look %d). Still %s to the game: missions, phone, shops and money work. Revert: Model Changer > Wear Their Look").c_str(),
                 i18n::tr(whoName(w)).c_str(), modelLabel(model).c_str(), g_st[w].look, i18n::tr(whoName(w)).c_str());
    if (body == 'k' || body == 'i')
        util::notify(i18n::tr("%s's look is made for a child's body: on %s it can look stretched").c_str(), modelLabel(model).c_str(), i18n::tr(whoName(w)).c_str());
    else if (body == 'M' || body == 'F' || body == 'b')
        util::notify(i18n::tr("%s's look is made for a bigger body: on %s some of it can look off").c_str(), modelLabel(model).c_str(), i18n::tr(whoName(w)).c_str());
    else if (fits >= 0 && fits != w)
        util::notify(i18n::tr("Match Body is off: %s's look is made for %s's body, so on %s it can look stretched").c_str(),
                     modelLabel(model).c_str(), i18n::tr(whoName(fits)).c_str(), i18n::tr(whoName(w)).c_str());
    ui::refresh();
    return 1;
}

// Another of the character's looks (dir +1 / -1), as a job.
void nextLook(int dir) {
    load();
    const int w = who(game::me());
    if (w < 0 || !g_st[w].on) return util::notify("%s", i18n::tr("Wear a character's look first (Model Changer > Choose a Model)").c_str());
    jobs::post(i18n::tr("Changing the look").c_str(), [w, dir] {
        const Ped me = game::me();
        const int n = looks::countOf(me, g_st[w].model);
        if (n <= 0) return util::notify("%s", i18n::tr("This character's looks can't be read right now").c_str());
        g_st[w].look = ((g_st[w].look + dir) % n + n) % n;
        g_paused[w] = false;
        g_custom[w] = Custom{};  // 0.13.1: your changes were to the last look
        if (apply(w, me, false)) {
            save();
            util::notify(i18n::tr("%s: look %d of %d").c_str(), modelLabel(g_st[w].model).c_str(), g_st[w].look, n);
        }
        ui::refresh();
    });
}

// Restore Original Character). False only when there was a swap to undo and the game refused it now.
bool swapBackSaying() {
    const int from = game::swappedFrom();
    if (from < 0) return true;
    std::string why;
    const int r = game::swapBack(&why);
    if (r > 0)
        util::notify(i18n::tr("Back to %s: Match Body had switched you to %s for a look").c_str(), i18n::tr(whoName(from)).c_str(),
                     i18n::tr(whoName(1 - from)).c_str());
    else if (r < 0)
        util::notify(i18n::tr("Couldn't switch you back to %s: %s. Press Restore Original Character again on foot, outside a vehicle or mission").c_str(),
                     i18n::tr(whoName(from)).c_str(), why.c_str());
    return r >= 0;
}

// Back to yourself (a job): Jason's or Lucia's own look, then the clothes their wardrobe says they wear; and back into the
void revert() {
    load();
    const int w = who(game::me());
    if (w < 0) return util::notify("%s", i18n::tr("Revert works as Jason or Lucia: Restore Original Character first").c_str());
    if (!g_st[w].on) {
        if (game::swappedFrom() >= 0 && game::swappedFrom() != w) {
            jobs::post(i18n::tr("Back to your own look").c_str(), [] { swapBackSaying(); ui::refresh(); });
            return;
        }
        return util::notify(i18n::tr("%s already looks like themselves").c_str(), i18n::tr(whoName(w)).c_str());
    }
    g_st[w].on = false;
    g_paused[w] = false;
    g_expect[w].clear();
    g_watching[w] = false;
    save();
    g_back[w].guard = true;
    g_back[w].paused = false;
    g_back[w].sameAgain = 0;
    g_back[w].lastFixed.clear();
    g_back[w].cleanSig = 0;
    g_back[w].fixFailedInRow = 0;
    g_back[w].donorTriedAt = g_back[w].baseTriedAt = -1e9;
    g_back[w].learning = false;
    save();
    jobs::post(i18n::tr("Back to your own look").c_str(), [w] {
        const bool ok = restoreLead(w, game::me(), true, 1.5, "Revert");
        if (ok) { g_back[w].restored = true; g_back[w].settled.clear(); save(); }
        if (ok) util::notify(i18n::tr("%s looks like themselves again").c_str(), i18n::tr(whoName(w)).c_str());
        if (ok) swapBackSaying();  // 0.12.0: and back into the lead Match Body swapped you from
        if (!ok) util::notify(i18n::tr("The game keeps dressing %s in that look: press Restore Original Character again outside a mission "
                                   "or cutscene (ViceHook.log, \"way back\")").c_str(), i18n::tr(whoName(w)).c_str());
        ui::refresh();
    });
}

bool anyOn() {
    load();
    return g_st[0].on || g_st[1].on;
}
bool anyWorn() {
    load();
    return anyOn() || g_back[0].guard || g_back[1].guard;
}

// Restore Original Character (worker fiber, waits). A worn look is kept on purpose, across loads and restarts (Keep It
// On), so the ped you see after a restart can be Jason or Lucia in someone's look: the game says they're your own
// character, and Restore used to stop there ("You're already your own character"). Now both leads' saved looks are
// switched off (neither comes back after a load or a swap) and the lead you are goes back to themselves with nothing of
// the look left and nothing added (restoreLead). 0: nothing to do (no look ever worn, or nothing of it on you); 1: done;
// -1: a piece of the look stayed (said). `whoOut` gets the lead you are ("" when neither).
// takes one off as the last look's (a jacket the look had too). Not while a look is on (the outfit is worn in it).
void chose(const Ped& p) {
    load();
    const int w = who(p);
    if (w < 0 || g_st[w].on) return;
    std::vector<metaped::Worn> on;
    if (!piecesOn(p, &on)) return;
    Back& b = g_back[w];
    size_t added = 0;
    for (const metaped::Worn& x : on)
        if ((metaped::listable(x.cat) || metaped::hair(x.cat)) && !has(b.chosen, x.item)) b.chosen.push_back(x.item), ++added;
    if (b.chosen.size() > 400) b.chosen.erase(b.chosen.begin(), b.chosen.end() - 400);
    if (added) save();
}
int takeOff(std::string* whoOut, bool forOutfit) {
    load();
    if (!anyWorn()) return 0;
    const bool wasOn = anyOn();
    const Ped me = game::me();
    const int w = who(me);
    if (whoOut) *whoOut = w >= 0 ? whoName(w) : "";
    // Nothing of the look on them: they're themselves. Asked only once this way back has put them back at least once (or
    // knows what they wore before the look): a lead last "restored" by an earlier build can wear what that build put on
    // (its default look's hair and clothes), which isn't the look's, so the first Restore always builds them afresh.
    if (!wasOn && w >= 0 && (forOutfit || g_back[w].restored || !g_back[w].before.empty())) {
        know(w, me);
        std::vector<metaped::Worn> left;
        if (leftOver(w, me, &left, true) == 0) return 0;
    }
    for (int i = 0; i < 2; ++i) {
        if (g_st[i].on) util::log("way back: %s's saved look (%s) switched off by %s", whoName(i), modelLabel(g_st[i].model).c_str(),
                                  forOutfit ? "an outfit" : "Restore Original Character");
        g_st[i].on = false;
        g_paused[i] = false;
        g_expect[i].clear();
        g_watching[i] = false;
        g_back[i].paused = false;
        g_back[i].fixes = 0;
        g_back[i].bad = 0;
        g_back[i].sameAgain = 0;
        g_back[i].lastFixed.clear();
        g_back[i].cleanSig = 0;
        g_back[i].fixFailedInRow = 0;
        g_back[i].donorTriedAt = g_back[i].baseTriedAt = -1e9;  // your own Restore asks a hidden ped again at once
        g_back[i].learning = false;
    }
    save();
    if (w < 0) return wasOn ? 1 : 0;  // you're neither lead: the saved looks are off, the guard sees to them later
    g_back[w].guard = true;
    // An outfit going on next (forOutfit): the look off and nothing more (the outfit is what they'll wear), not watched.
    const bool ok = forOutfit ? restoreLead(w, me, true, 0.0, "an outfit", false) : restoreLead(w, me, true, 1.5, "Restore Original Character");
    if (ok) {  // put back once: later wardrobe changes are theirs (the snapshot only protects their pieces now)
        g_back[w].restored = true;
        if (!forOutfit) g_back[w].settled.clear();  // your own Restore worked: the guard watches everything again
        save();
    }
    if (!ok)
        util::notify(i18n::tr("The game keeps dressing %s in that look: press Restore Original Character again outside a mission "
                              "or cutscene (ViceHook.log, \"way back\")").c_str(), i18n::tr(whoName(w)).c_str());
    ui::refresh();
    return ok ? 1 : -1;
}

// What they wear, as one number: the same items in any order give the same number (0 never comes back).
uint64_t outfitSig(const std::vector<metaped::Worn>& on) {
    std::vector<uint32_t> v = itemsOf(on);
    std::sort(v.begin(), v.end());
    uint64_t h = 1469598103934665603ull;
    for (uint32_t i : v) { h ^= i; h *= 1099511628211ull; }
    return h ? h : 1;
}
bool sameItems(const std::vector<metaped::Worn>& a, const std::vector<metaped::Worn>& b) {
    std::vector<uint32_t> x = itemsOf(a), y = itemsOf(b);
    std::sort(x.begin(), x.end());
    std::sort(y.begin(), y.end());
    return x == y;
}

// The guard (UI fiber, from tick): a lead who has worn a look and wears none now is looked at once a second; a piece of
// the look on them two looks in a row and it comes off (a job): clothes and hair by item, a head or body by building them
// they wore when last found clean is remembered, and while it's still that, nothing else is done; their wardrobe (a walk
// of the inventory) is only read when a piece of the look is really on them. The same pieces back after kSameAgain fixes
// are left alone for good (settled: the game, or the lead's own record, keeps them), and more than kGuardMost fixes in
// five minutes pause it until your own Restore, Revert or the next look (kept in wear_look.ini); both are said.
void backTick(double now) {
    if (now < g_backNext) return;
    g_backNext = now + kGuardEvery;
    for (Back& d : g_back)  // what each lead wears without the look, written when it's been a while (whatever happens below)
        if (d.selfDirty && now - d.selfSaved > kSelfSaveEvery) {
            for (Back& e : g_back) e.selfDirty = false, e.selfSaved = now;  // one write holds both
            save();
            break;
        }
    const Ped me = game::me();
    const int w = who(me);
    if (w < 0 || g_st[w].on || !g_back[w].guard || g_back[w].paused || g_applying || jobs::busy()) return;
    if (now - g_controlSince < kAfterControl || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return;
    Back& b = g_back[w];
    {   // A look of the lead's own model (Jason in one of Jason's looks): its pieces are their own head and body, nothing of
        // another model's to take off, and guarding them rebuilt the lead every few seconds, on every save, until the pause
        // (#124, GoodSmarts). The guard is dropped (wearing another model's look turns it on again).
        const uint64_t own = game::modelOf(me), worn = b.donorModel ? b.donorModel : g_st[w].model;
        if (own && worn == own) {
            util::log("way back: %s's look was of their own model: nothing to guard", whoName(w));
            b.guard = false;
            b.donor.clear(), b.donorModel = 0, b.donorLook = -1;
            save();
            return;
        }
    }
    if (b.donor.empty() && g_st[w].model && (!b.learning || now - b.learnedAt > kRetryHidden)) {
        // The look's pieces not read yet (a look worn before this build, or the other lead): read as a job (again after
        // kRetryHidden if that found nothing).
        b.learning = true;
        b.learnedAt = now;
        b.donorTriedAt = b.baseTriedAt = -1e9;  // this ask is itself held back by learnedAt: the read goes ahead
        jobs::post(i18n::tr("Back to your own look").c_str(), [w, me] { if (game::me() == me) know(w, me); });
        return;
    }
    std::vector<metaped::Worn> on, left;
    if (b.donor.empty()) { b.bad = 0; return; }  // nothing to check by
    const bool timed = perflog::on();  // perf_log: which part of the guard's look costs what
    double t0 = timed ? util::now() : 0;
    const bool read = piecesOn(me, &on);
    if (timed) perflog::add("wearlook: way back, reading the pieces", (util::now() - t0) * 1000.0);
    if (!read) { b.bad = 0; return; }  // unreadable now (loading)
    const uint64_t sig = outfitSig(on);
    if (sig == b.cleanSig) { b.bad = 0; return; }  // what they wore when last found clean: nothing changed
    if (timed) t0 = util::now();
    lookPieces(b, on, &left, true);
    if (timed) perflog::add("wearlook: way back, the look's pieces", (util::now() - t0) * 1000.0);
    if (!left.empty()) {  // a piece of the look on them: their wardrobe has the last word (read at most every 5 s)
        if (timed) t0 = util::now();
        const std::vector<uint32_t>& mine = wardrobeOf(w, false);
        if (timed) perflog::add("wearlook: way back, the wardrobe", (util::now() - t0) * 1000.0);
        if (b.wardrobeOk) {
            left.erase(std::remove_if(left.begin(), left.end(), [&mine](const metaped::Worn& x) { return has(mine, x.item); }), left.end());
        } else {
            // It couldn't be read: clothes are never taken off on a guess (asked again in 5 s); a head or body piece of the
            // look still is, as the wardrobe never holds those.
            left.erase(std::remove_if(left.begin(), left.end(), [](const metaped::Worn& x) { return !metaped::bodyPart(x.cat); }), left.end());
            if (left.empty()) { b.bad = 0; return; }  // not known to be clean: checked again next time
        }
    }
    if (left.empty()) {
        // nothing of the look on them: this is them now (a wardrobe change included), what the guard puts back. Never with
        // a piece it left alone: that one is the look's, and Restore would put it back on them.
        b.bad = 0;
        b.cleanSig = sig;
        if (failsafe::health(me, w) == 0) return;  // 0.12.0 (#149): no head or body is never kept as them (failsafe.cpp)
        std::vector<metaped::Worn> them = on;
        them.erase(std::remove_if(them.begin(), them.end(), [&b](const metaped::Worn& x) { return has(b.settled, x.item); }), them.end());
        if (!sameItems(them, b.self)) {
            b.self = them;
            b.selfDirty = true;
            if (now - b.selfSaved > kSelfSaveEvery) { b.selfDirty = false; b.selfSaved = now; save(); }
        }
        return;
    }
    if (++b.bad < 2) return;
    b.bad = 0;
    std::vector<uint32_t> items = itemsOf(left);
    std::sort(items.begin(), items.end());
    // The same pieces back soon after the last fix (within kSameWithin of it finishing) count toward leaving them alone; a
    // relapse much later (a save made in the look, loaded again) starts the count over and is fixed as usual.
    if (items == b.lastFixed && now - b.lastFixAt < kSameWithin) ++b.sameAgain;
    else b.lastFixed = items, b.sameAgain = 0;
    bool bodyIn = false;
    for (const metaped::Worn& x : left) bodyIn |= metaped::bodyPart(x.cat);
    // A head or body is only left alone when the fixes didn't hold even at the time (the lead's own record builds it): one
    // that came off and came back is fought, and the pause below caps what that costs.
    if (b.sameAgain >= kSameAgain && (!bodyIn || b.fixFailedInRow >= 2)) {  // straight back every time: the game's, not something to fight
        for (uint32_t i : items)
            if (!has(b.settled, i)) b.settled.push_back(i);
        if (b.settled.size() > 400) b.settled.erase(b.settled.begin(), b.settled.end() - 400);
        b.sameAgain = 0;
        b.lastFixed.clear();
        save();
        util::log("way back: the game put the same pieces of the look back on %s after %d fixes: left alone from now on (%s)", whoName(w),
                  kSameAgain, named(left).c_str());
        util::notify(i18n::tr("The game keeps dressing %s in a look they wore: press Restore Original Character outside a mission or cutscene").c_str(),
                     i18n::tr(whoName(w)).c_str());
        return;
    }
    if (now - b.winStart > kGuardWindow) b.winStart = now, b.fixes = 0;
    if (++b.fixes > kGuardMost) {
        // Paused until you press Restore Original Character or Revert, or wear a look: kept in wear_look.ini, so a restart
        // doesn't start the same fixes over every session (#116: 15 fps in every session from a pause that didn't last).
        b.paused = true;
        save();
        util::log("way back: the game put the look's pieces back on %s %d times in %.0f minutes: paused (%s); until Restore Original Character",
                  whoName(w), b.fixes - 1, kGuardWindow / 60.0, named(left).c_str());
        util::notify(i18n::tr("The game keeps dressing %s in a look they wore: press Restore Original Character outside a mission or cutscene").c_str(),
                     i18n::tr(whoName(w)).c_str());
        return;
    }
    const bool body = bodyIn;
    util::log("way back: pieces of the look they wore are on %s again: %s", whoName(w), named(left).c_str());
    jobs::post(i18n::tr("Back to your own look").c_str(), [w, me, body] {
        if (game::me() != me) return;
        const bool held = restoreLead(w, me, body, 2.0, "the guard");
        Back& g = g_back[w];
        g.lastFixAt = util::now();
        // a fix that didn't hold although the lead was built afresh: their record (or the game) builds it back. A build
        // that was refused (dead, no record) says nothing about that.
        if (held) g.fixFailedInRow = 0;
        else if (!g_rebuildRefused) ++g.fixFailedInRow;
    });
}

// UI fiber, every frame (cheap: a look at the character once a second while a look is worn).
void tick(double now) {
    load();
    if (now < g_next) return;
    g_next = now + kEvery;
    const Ped me = game::me();
    const int w = who(me);
    if (me != g_lastMe) { g_lastMe = me; g_controlSince = now; }  // a new ped (a load, a switch): give the game a moment
    const bool timed = perflog::on();
    double t0 = timed ? util::now() : 0;
    backTick(now);  // the way back: a lead who wears no look kept in their own
    if (timed) perflog::add("wearlook: the way back", (util::now() - t0) * 1000.0);
    if (w < 0 || !g_st[w].on || !g_keep || g_paused[w] || g_applying || jobs::busy()) return;
    if (now - g_controlSince < kAfterControl || now - g_lastApply < kAgainAfter) return;
    if (CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return;
    if (timed) t0 = util::now();
    const bool shown = showing(w, me);
    if (timed) perflog::add("wearlook: is the look on", (util::now() - t0) * 1000.0);
    if (shown) return;
    if (g_watching[w]) sayWhatWent(w, me);  // 0.13.1: what the game put back, for the log
    // The game dressed them again (or the look was never put on this session): put it back.
    if (now - g_winStart > 60.0) g_winStart = now, g_winCount = 0;
    if (++g_winCount > kMostPerMinute) {
        g_paused[w] = true;
        util::log("wear look: the game put %s's own look back %d times in a minute: paused", whoName(w), g_winCount - 1);
        util::notify(i18n::tr("Wear Their Look paused: the game keeps dressing %s itself (a mission outfit?). Wear Again in Model Changer > Wear Their Look").c_str(),
                     i18n::tr(whoName(w)).c_str());
        return;
    }
    const bool first = !g_watching[w];
    jobs::post(i18n::tr("Putting the look back").c_str(), [w, me, first] {
        if (game::me() != me) return;
        apply(w, me, !first);
    });
}

// Wear Again: the watcher un-paused and the look put on now.
void again() {
    load();
    const int w = who(game::me());
    if (w < 0 || !g_st[w].on) return util::notify("%s", i18n::tr("Wear a character's look first (Model Changer > Choose a Model)").c_str());
    g_paused[w] = false;
    g_winCount = 0;
    jobs::post(i18n::tr("Putting the look back").c_str(), [w] { apply(w, game::me(), false); ui::refresh(); });
}

// restored kept as them, so the guard never puts back a look without a head or body.
int lookLeft(const Ped& p) {
    load();
    const int w = who(p);
    if (w < 0) return -1;
    if (g_st[w].on) return 1;
    std::vector<metaped::Worn> left;
    return leftOver(w, p, &left, false, true) > 0 ? 1 : 0;
}
void standDown() {
    load();
    for (int i = 0; i < 2; ++i) {
        if (g_st[i].on) util::log("way back: %s's saved look (%s) switched off by the restore failsafe", whoName(i), modelLabel(g_st[i].model).c_str());
        g_st[i].on = false;
        g_paused[i] = false;
        g_expect[i].clear();
        g_watching[i] = false;
        Back& b = g_back[i];
        b.paused = false;
        b.fixes = b.bad = b.sameAgain = b.fixFailedInRow = 0;
        b.lastFixed.clear();
        b.cleanSig = 0;
        b.learning = false;
    }
    save();
}
// chose is kept, on a lead whose head and body are whole again.
int onMask() {
    load();
    return (g_st[0].on ? 1 : 0) | (g_st[1].on ? 2 : 0);
}
void resume(int mask) {
    load();
    bool any = false;
    for (int i = 0; i < 2; ++i) {
        if (!(mask & (1 << i)) || g_st[i].on || !g_st[i].model) continue;
        g_st[i].on = true;
        g_paused[i] = false;
        any = true;
        util::log("wear look: %s's look (%s) on again after the repair: it goes back on in a moment", whoName(i), modelLabel(g_st[i].model).c_str());
    }
    if (!any) return;
    g_winCount = 0;
    save();
}
void adopt(int w, const std::vector<metaped::Worn>& pieces) {
    load();
    if (w < 0 || w > 1 || pieces.empty()) return;
    Back& b = g_back[w];
    b.settled.clear();  // what the guard left alone was about a look that's gone now
    b.before = b.self = pieces;
    b.restored = true;
    b.selfDirty = false;
    b.selfSaved = util::now();
    b.cleanSig = 0;
    b.chosen.clear();
    save();
    util::log("way back: %s's clean look is the restore failsafe's now (%zu pieces)", whoName(w), pieces.size());
}

// A piece put on or taken off is a change to the look, kept and put back with it. Not while the look itself goes on.
void pieceOn(const Ped& p, const metaped::Worn& x) {
    load();
    const int w = who(p);
    if (w < 0 || !g_st[w].on || g_applying || !x.item) return;
    Custom& c = g_custom[w];
    c.off.erase(std::remove(c.off.begin(), c.off.end(), x.item), c.off.end());
    c.off.erase(std::remove(c.off.begin(), c.off.end(), uint32_t(x.key.lo)), c.off.end());
    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [&x](const metaped::Worn& y) { return y.item == x.item; }), c.add.end());
    c.add.push_back(x);
    pruneCustom(w, p);
    save();
    util::log("wear look: %s: %08X put on over %s's look (kept with it: %zu on, %zu off)", whoName(w), x.item, modelLabel(g_st[w].model).c_str(), c.add.size(), c.off.size());
}
void pieceOff(const Ped& p, uint32_t item) {
    load();
    const int w = who(p);
    if (w < 0 || !g_st[w].on || g_applying || !item) return;
    Custom& c = g_custom[w];
    const size_t had = c.add.size();
    c.add.erase(std::remove_if(c.add.begin(), c.add.end(), [item](const metaped::Worn& y) { return y.item == item || uint32_t(y.key.lo) == item; }), c.add.end());
    if (c.add.size() == had && !has(c.off, item)) c.off.push_back(item);  // a piece of the look itself
    save();
    util::log("wear look: %s: %08X taken off %s's look (kept with it: %zu on, %zu off)", whoName(w), item, modelLabel(g_st[w].model).c_str(), c.add.size(), c.off.size());
}
// False when the build didn't hold: the look is back as the game makes it, the clothes dropped, and it says so.
bool bake(const Ped& p) {
    load();
    const int w = who(p);
    if (w < 0 || !g_st[w].on || g_applying) return true;
    g_applying = true;
    std::string why;
    const bool ok = bakeInner(w, p, &why);
    if (!ok) {
        util::log("wear look: %s: the look wouldn't build with that change (%s): the look as the game makes it, clothes dropped", whoName(w), why.c_str());
        dropClothes(w);
        const State st = g_st[w];
        std::string wf;
        looks::wearFrom(p, st.model, st.look, &wf);
        wardrobe::dressOverLook(p, g_custom[w].add, {});
        save();
        util::notify("%s", i18n::tr("Wear Their Look: these clothes can't be built into this look. The look is back as it was (accessories and hair are kept)").c_str());
    }
    g_lastApply = util::now();
    g_applying = false;
    return ok;
}
bool lookOn(const Ped& p) {
    load();
    const int w = who(p);
    return w >= 0 && g_st[w].on;
}
bool applying() { return g_applying; }
bool customized() {
    load();
    const int w = who(game::me());
    return w >= 0 && g_st[w].on && (!g_custom[w].add.empty() || !g_custom[w].off.empty());
}
// Put Clothes Back on a lead in a look: your changes dropped, the look put on again as the game makes it.
void resetLook() {
    load();
    const int w = who(game::me());
    if (w < 0 || !g_st[w].on) return;
    g_custom[w] = Custom{};
    save();
    util::log("wear look: %s's changes to %s's look dropped", whoName(w), modelLabel(g_st[w].model).c_str());
    g_paused[w] = false;
    g_winCount = 0;
    jobs::post(i18n::tr("Putting the look back").c_str(), [w] {
        if (apply(w, game::me(), true))
            util::notify(i18n::tr("%s is back in %s's look as it was").c_str(), i18n::tr(whoName(w)).c_str(), modelLabel(g_st[w].model).c_str());
        ui::refresh();
    });
}

// The simulator: forget what was loaded (a new session).
void testReset() { g_custom[0] = g_custom[1] = Custom{}; for (Back& b : g_back) b = Back{}; g_loaded = false; g_st[0] = g_st[1] = State{}; g_expect[0].clear(); g_expect[1].clear(); g_expectHead[0] = g_expectHead[1] = 0; g_watching[0] = g_watching[1] = false; g_paused[0] = g_paused[1] = false; }
}  // namespace wearlook

// === KastCity Unit: bodyshape ===
#if defined(_WIN32) && defined(_MSC_VER)
#include <intrin.h>
#include <tlhelp32.h>
#endif

namespace bodyshape {
namespace {

// ============================================================================================
//  What the sliders are
// ============================================================================================
enum Group { G_CHEST, G_BELLY, G_HIPS, G_LEGS, G_ARMS, G_BACK, G_COUNT };
const char* const kGroupName[G_COUNT] = {"Chest", "Belly & Waist", "Hips & Butt", "Legs", "Arms & Shoulders", "Back & Neck"};
const char* const kGroupDesc[G_COUNT] = {
    "Chest fat and muscle, breast size, height, spacing and roundness, cleavage, chest height.",
    "Belly fat, muscle and roundness, love handles.",
    "Hip fat, muscle, width and height; butt fat, muscle and size.",
    "Thigh and calf fat and muscle.",
    "Shoulder, upper arm and forearm fat and muscle, biceps, triceps.",
    "Back fat and muscle, neck fat and muscle."};

// kind 0: a shape control; 1: fat (Body Fat moves it with the rest); 2: muscle (Body Muscle moves it with the rest).
// more / less: the game's control ids for values above and below the character's own (less 0: one input only).
struct Control { const char* key; const char* label; int group; uint32_t more, less; int kind; };
const Control kControls[] = {
    {"chest_fat", "Chest Fat", G_CHEST, 0xFBC18785u, 0x47164EB7u, 1},
    {"chest_muscle", "Chest Muscle", G_CHEST, 0xF8CA1901u, 0, 2},
    {"breast_size", "Breast Size", G_CHEST, 0x377B0101u, 0x48F90678u, 0},
    {"breast_height", "Breast Height", G_CHEST, 0xF9BC636Eu, 0x12B6DD5Fu, 0},
    {"breast_spacing", "Breast Spacing", G_CHEST, 0xB3E7142Fu, 0x36C800C8u, 0},
    {"breast_round", "Breast Roundness", G_CHEST, 0x8A7D0C78u, 0xB2EFCB7Fu, 0},
    {"cleavage", "Cleavage", G_CHEST, 0xF9DC7B4Cu, 0xC7717EDFu, 0},
    {"chest_height", "Chest Height", G_CHEST, 0xA064C82Bu, 0x9B89A2B0u, 0},
    {"belly_fat", "Belly Fat", G_BELLY, 0xEFC858C0u, 0x74A5940Eu, 1},
    {"belly_muscle", "Belly Muscle", G_BELLY, 0x860A629Au, 0, 2},
    {"belly_round", "Belly Roundness", G_BELLY, 0xA1AEDE2Au, 0, 0},
    {"love_handles", "Love Handles", G_BELLY, 0xB0C81E7Fu, 0x9FFEC641u, 1},
    {"love_handles_muscle", "Love Handles Muscle", G_BELLY, 0x3F088CD7u, 0, 2},
    {"hip_fat", "Hip Fat", G_HIPS, 0x0978BF99u, 0x596B89F1u, 1},
    {"hip_muscle", "Hip Muscle", G_HIPS, 0xFC1AAED3u, 0, 2},
    {"hip_width", "Hip Width", G_HIPS, 0x6C83D62Bu, 0, 0},
    {"hip_height", "Hip Height", G_HIPS, 0xA64A2B22u, 0xEE16A69Cu, 0},
    {"butt_fat", "Butt Fat", G_HIPS, 0xB65F7951u, 0x1D70BFC2u, 1},
    {"butt_muscle", "Butt Muscle", G_HIPS, 0x2267FEEBu, 0, 2},
    {"butt_size", "Butt Size", G_HIPS, 0x5A502AE2u, 0, 0},
    {"thigh_fat", "Thigh Fat", G_LEGS, 0x525A6395u, 0x7636CA63u, 1},
    {"thigh_muscle", "Thigh Muscle", G_LEGS, 0x9E37DC2Eu, 0, 2},
    {"calf_fat", "Calf Fat", G_LEGS, 0x4C92B04Au, 0xB3925C52u, 1},
    {"calf_muscle", "Calf Muscle", G_LEGS, 0x798AA11Fu, 0, 2},
    {"shoulder_fat", "Shoulder Fat", G_ARMS, 0x6D8264CAu, 0xFB039566u, 1},
    {"shoulder_muscle", "Shoulder Muscle", G_ARMS, 0xAB82DA7Bu, 0, 2},
    {"upper_arm_fat", "Upper Arm Fat", G_ARMS, 0xC8A41369u, 0x5A7029E5u, 1},
    {"upper_arm_muscle", "Upper Arm Muscle", G_ARMS, 0x37657A6Bu, 0, 2},
    {"biceps", "Biceps", G_ARMS, 0xC0FD5915u, 0, 2},
    {"triceps", "Triceps", G_ARMS, 0xA981E727u, 0, 2},
    {"forearm_fat", "Forearm Fat", G_ARMS, 0x7E5F130Bu, 0x49C5AC98u, 1},
    {"forearm_muscle", "Forearm Muscle", G_ARMS, 0x33C4E1EAu, 0, 2},
    {"back_fat", "Back Fat", G_BACK, 0x722B3991u, 0xE79422CFu, 1},
    {"back_muscle", "Back Muscle", G_BACK, 0x083E8443u, 0, 2},
    {"neck_fat", "Neck Fat", G_BACK, 0x334633C1u, 0xEFC4DBFFu, 1},
    {"neck_muscle", "Neck Muscle", G_BACK, 0x97D111CFu, 0, 2},
};
constexpr int NC = int(sizeof kControls / sizeof kControls[0]);
constexpr float kCtlMin = -0.5f, kCtlMax = 1.5f;    // a control's value is kept inside this
constexpr float kMaxSize = 1.25f;                   // the largest body size (the floor is the character's own)

// Face shape: head bones moved or scaled. Kinds: scale along the head's side / up / forward / all axes, move sideways
// (mirrored on the right), up, forward, back. lo / hi in the bone's units (scale share or metres). Adults only: the
// head and the eyes can only grow a little (0.10 and 0.12), and with the size floor no child-like proportions can be
// made. Don't widen these.
enum FaceKind { F_SIDE, F_UP, F_FWD, F_ALL, F_MSIDE, F_MUP, F_MFWD, F_MBACK };
struct FaceCtl { const char* key; const char* label; int section; const char* bone[2]; int kind; float lo, hi; bool random; };
enum FaceSection { S_HEAD, S_JAW, S_CHEEKS, S_EYES, S_EARS, S_NECK, S_COUNT };
const char* const kFaceSection[S_COUNT] = {"Head", "Jaw & Chin", "Cheeks", "Eyes", "Ears", "Teeth & Neck"};
const FaceCtl kFace[] = {
    {"head_w", "Head Width", S_HEAD, {"bm_head", nullptr}, F_SIDE, -0.15f, 0.10f, true},
    {"head_h", "Head Height", S_HEAD, {"bm_head", nullptr}, F_UP, -0.15f, 0.10f, true},
    {"head_d", "Head Depth", S_HEAD, {"bm_head", nullptr}, F_FWD, -0.15f, 0.10f, true},
    {"occ", "Back of the Head", S_HEAD, {"bm_occipitalis", nullptr}, F_MBACK, -0.010f, 0.012f, true},
    {"jaw_s", "Jaw Size", S_JAW, {"fb_jaw", nullptr}, F_ALL, -0.12f, 0.12f, true},
    {"jaw_w", "Jaw Width", S_JAW, {"fb_jaw", nullptr}, F_SIDE, -0.25f, 0.25f, true},
    {"jaw_f", "Jaw Forward", S_JAW, {"fb_jaw", nullptr}, F_MFWD, -0.012f, 0.012f, true},
    {"jaw_u", "Jaw Height", S_JAW, {"fb_jaw", nullptr}, F_MUP, -0.012f, 0.012f, true},
    {"chin_s", "Chin Size", S_JAW, {"bm_chin", nullptr}, F_ALL, -0.30f, 0.30f, true},
    {"chin_w", "Chin Width", S_JAW, {"bm_chin", nullptr}, F_SIDE, -0.30f, 0.30f, true},
    {"chin_f", "Chin Forward", S_JAW, {"bm_chin", nullptr}, F_MFWD, -0.012f, 0.012f, true},
    {"chin_u", "Chin Height", S_JAW, {"bm_chin", nullptr}, F_MUP, -0.012f, 0.012f, true},
    {"cheek_s", "Cheek Fullness", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_ALL, -0.30f, 0.30f, true},
    {"cheek_o", "Cheeks Out", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_MSIDE, -0.010f, 0.010f, true},
    {"cheek_u", "Cheek Height", S_CHEEKS, {"bm_l_cheek", "bm_r_cheek"}, F_MUP, -0.010f, 0.010f, true},
    {"eye_s", "Eye Size", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_ALL, -0.12f, 0.12f, true},
    {"eye_o", "Eye Spacing", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MSIDE, -0.004f, 0.004f, true},
    {"eye_u", "Eye Height", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MUP, -0.004f, 0.004f, true},
    {"eye_f", "Eye Depth", S_EYES, {"fb_l_eyeball", "fb_r_eyeball"}, F_MFWD, -0.004f, 0.004f, true},
    {"iris_s", "Iris Size", S_EYES, {"fb_l_iris", "fb_r_iris"}, F_ALL, -0.25f, 0.25f, false},
    {"pupil_s", "Pupil Size", S_EYES, {"fb_l_pupil", "fb_r_pupil"}, F_ALL, -0.50f, 0.80f, false},
    {"ear_s", "Ear Size", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_ALL, -0.25f, 0.30f, true},
    {"ear_o", "Ears Out", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_MSIDE, -0.008f, 0.008f, true},
    {"ear_u", "Ear Height", S_EARS, {"earrig_l_canal", "earrig_r_canal"}, F_MUP, -0.008f, 0.008f, true},
    {"ear_lobe", "Earlobe Size", S_EARS, {"earrig_l_lobe", "earrig_r_lobe"}, F_ALL, -0.40f, 0.60f, true},
    {"ear_top_u", "Ear Tips Height", S_EARS, {"earrig_l_top", "earrig_r_top"}, F_MUP, -0.006f, 0.008f, true},
    {"ear_top_o", "Ear Tips Out", S_EARS, {"earrig_l_top", "earrig_r_top"}, F_MSIDE, -0.006f, 0.008f, true},
    {"teeth_s", "Teeth Size", S_NECK, {"fb_teeth_root_top", "fb_teeth_root_bot"}, F_ALL, -0.12f, 0.15f, false},
    {"throat", "Throat", S_NECK, {"bm_throat2", nullptr}, F_MFWD, -0.008f, 0.010f, true},
    {"neck_w", "Neck Sides", S_NECK, {"bm_l_mastoid2", "bm_r_mastoid2"}, F_MSIDE, -0.008f, 0.010f, true},
};
constexpr int NF = int(sizeof kFace / sizeof kFace[0]);

// Clothes fit, in centimetres: a garment's own bones move outward (or inward) from the body. The last two move body
// bones along their own line (shoulder width, arm length), only longer.
struct FitCtl { const char* key; const char* label; const char* desc; float lo; };
const FitCtl kFit[] = {
    {"chest", "Clothes at the Chest", "Moves the clothes away from the body (or onto it) around the chest.", -6.f},
    {"waist", "Clothes at the Waist", "Around the waist and belly.", -6.f},
    {"hips", "Clothes at the Hips", "Around the hips and the butt.", -6.f},
    {"legs", "Clothes at the Legs", "Around the thighs and knees.", -6.f},
    {"shoulders", "Clothes at the Shoulders", "Around the shoulders and the neck.", -6.f},
    {"bust", "Bust of the Clothes", "The cups of a bra or a top's bust.", -6.f},
    {"shoulder_w", "Shoulder Width", "Each shoulder further out: the body and what's worn on it move together.", 0.f},
    {"arm_len", "Arm Length", "Longer arms: the body and what's worn on it move together.", 0.f},
};
constexpr int NFIT = int(sizeof kFit / sizeof kFit[0]);
constexpr int kFitAxial = 6;     // groups from here on move along the bone
constexpr float kFitHi = 10.f;   // centimetres
struct FitBone { const char* name; int grp; };
const FitBone kFitBones[] = {
    {"gm_bra_c_spine4_c", 5}, {"gm_bra_l_breast01_c", 5}, {"gm_bra_l_breast02_c", 5}, {"gm_bra_l_breast02_i", 5},
    {"gm_bra_l_breast02_o", 5}, {"gm_bra_l_breast03_c", 5}, {"gm_bra_l_breast03_i", 5}, {"gm_bra_l_breast03_o", 5},
    {"gm_bra_l_breast04_c", 5}, {"gm_bra_l_breast04_i", 5}, {"gm_bra_l_strap01_c", 5}, {"gm_bra_r_breast01_c", 5},
    {"gm_bra_r_breast02_c", 5}, {"gm_bra_r_breast02_i", 5}, {"gm_bra_r_breast02_o", 5}, {"gm_bra_r_breast03_c", 5},
    {"gm_bra_r_breast03_i", 5}, {"gm_bra_r_breast03_o", 5}, {"gm_bra_r_breast04_c", 5}, {"gm_bra_r_breast04_i", 5},
    {"gm_bra_r_strap01_c", 5},
    {"gm_l01_c_pelvis_cb", 2}, {"gm_l01_c_pelvis_cf", 2}, {"gm_l01_c_pelvis_cm", 2}, {"gm_l01_c_pelvis_l", 2},
    {"gm_l01_c_pelvis_lb", 2}, {"gm_l01_c_pelvis_lf", 2}, {"gm_l01_c_pelvis_r", 2}, {"gm_l01_c_pelvis_rb", 2},
    {"gm_l01_c_pelvis_rf", 2},
    {"gm_l01_c_spine0_cb", 1}, {"gm_l01_c_spine0_cf", 1}, {"gm_l01_c_spine0_l", 1}, {"gm_l01_c_spine0_lb", 1},
    {"gm_l01_c_spine0_lf", 1}, {"gm_l01_c_spine0_r", 1}, {"gm_l01_c_spine0_rb", 1}, {"gm_l01_c_spine0_rf", 1},
    {"gm_l01_c_spine1_cb", 1}, {"gm_l01_c_spine1_cf", 1}, {"gm_l01_c_spine1_l", 1}, {"gm_l01_c_spine1_lb", 1},
    {"gm_l01_c_spine1_lf", 1}, {"gm_l01_c_spine1_r", 1}, {"gm_l01_c_spine1_rb", 1}, {"gm_l01_c_spine1_rf", 1},
    {"gm_l01_l_knee_cb", 3}, {"gm_l01_l_knee_cf", 3}, {"gm_l01_l_knee_i", 3}, {"gm_l01_l_knee_o", 3},
    {"gm_l01_l_thigh01_cb", 3}, {"gm_l01_l_thigh01_cf", 3}, {"gm_l01_l_thigh01_i", 3}, {"gm_l01_l_thigh01_o", 3},
    {"gm_l01_l_thigh02_cb", 3}, {"gm_l01_l_thigh02_cf", 3}, {"gm_l01_l_thigh02_i", 3}, {"gm_l01_l_thigh02_o", 3},
    {"gm_l01_l_thighbutt_cb", 2},
    {"gm_l01_r_knee_cb", 3}, {"gm_l01_r_knee_cf", 3}, {"gm_l01_r_knee_i", 3}, {"gm_l01_r_knee_o", 3},
    {"gm_l01_r_thigh01_cb", 3}, {"gm_l01_r_thigh01_cf", 3}, {"gm_l01_r_thigh01_i", 3}, {"gm_l01_r_thigh01_o", 3},
    {"gm_l01_r_thigh02_cb", 3}, {"gm_l01_r_thigh02_cf", 3}, {"gm_l01_r_thigh02_i", 3}, {"gm_l01_r_thigh02_o", 3},
    {"gm_l01_r_thighbutt_cb", 2},
    {"gm_u01_c_neck1_cb", 4}, {"gm_u01_c_neck1_cf", 4}, {"gm_u01_c_neck1_lb", 4}, {"gm_u01_c_neck1_lf", 4},
    {"gm_u01_c_neck1_rb", 4}, {"gm_u01_c_neck1_rf", 4},
    {"gm_u01_c_pelvis_cb", 2}, {"gm_u01_c_pelvis_cf", 2}, {"gm_u01_c_pelvis_l", 2}, {"gm_u01_c_pelvis_lb", 2},
    {"gm_u01_c_pelvis_lf", 2}, {"gm_u01_c_pelvis_r", 2}, {"gm_u01_c_pelvis_rb", 2}, {"gm_u01_c_pelvis_rf", 2},
    {"gm_u01_c_spine0_cb", 1}, {"gm_u01_c_spine0_cf", 1}, {"gm_u01_c_spine0_l", 1}, {"gm_u01_c_spine0_lb", 1},
    {"gm_u01_c_spine0_lf", 1}, {"gm_u01_c_spine0_r", 1}, {"gm_u01_c_spine0_rb", 1}, {"gm_u01_c_spine0_rf", 1},
    {"gm_u01_c_spine1_cb", 1}, {"gm_u01_c_spine1_cf", 1}, {"gm_u01_c_spine1_l", 1}, {"gm_u01_c_spine1_lb", 1},
    {"gm_u01_c_spine1_lf", 1}, {"gm_u01_c_spine1_r", 1}, {"gm_u01_c_spine1_rb", 1}, {"gm_u01_c_spine1_rf", 1},
    {"gm_u01_c_spine3_cb", 0}, {"gm_u01_c_spine3_cf", 0}, {"gm_u01_c_spine3_l", 0}, {"gm_u01_c_spine3_lb", 0},
    {"gm_u01_c_spine3_lf", 0}, {"gm_u01_c_spine3_r", 0}, {"gm_u01_c_spine3_rb", 0}, {"gm_u01_c_spine3_rf", 0},
    {"gm_u01_c_spine4_cb", 0}, {"gm_u01_c_spine4_cf", 0}, {"gm_u01_c_spine4_lb", 0}, {"gm_u01_c_spine4_lf", 0},
    {"gm_u01_c_spine4_rb", 0}, {"gm_u01_c_spine4_rf", 0},
    {"gm_u01_c_spine5_cb", 0}, {"gm_u01_c_spine5_cf", 0}, {"gm_u01_c_spine5_lb", 0}, {"gm_u01_c_spine5_lf", 0},
    {"gm_u01_c_spine5_rb", 0}, {"gm_u01_c_spine5_rf", 0},
    {"gm_u01_c_thigh01_cb", 3}, {"gm_u01_c_thigh01_cf", 3}, {"gm_u01_c_trap", 4},
    {"gm_u01_l_armpit", 0}, {"gm_u01_l_delt_b", 4}, {"gm_u01_l_delt_f", 4}, {"gm_u01_l_delt_o", 4},
    {"gm_u01_l_thigh01_cb", 3}, {"gm_u01_l_thigh01_cf", 3}, {"gm_u01_l_thigh01_o", 3}, {"gm_u01_l_trap", 4},
    {"gm_u01_r_armpit", 0}, {"gm_u01_r_delt_b", 4}, {"gm_u01_r_delt_f", 4}, {"gm_u01_r_delt_o", 4},
    {"gm_u01_r_thigh01_cb", 3}, {"gm_u01_r_thigh01_cf", 3}, {"gm_u01_r_thigh01_o", 3}, {"gm_u01_r_trap", 4},
    {"skel_l_upperarm", 6}, {"skel_r_upperarm", 6},
    {"skel_l_forearm", 7}, {"skel_r_forearm", 7}, {"skel_l_hand", 7}, {"skel_r_hand", 7},
};
constexpr int NFB = int(sizeof kFitBones / sizeof kFitBones[0]);

// Bounce: 0 is the game's own motion.
struct BounceCtl { const char* key; const char* label; const char* desc; float hi, def; };
const BounceCtl kBounce[] = {
    {"breast", "Breast Bounce", "Breasts bounce as the body moves (0: the game's own motion). Clothing moves with "
                                "them.", 200.f, 0.f},
    {"butt", "Butt Bounce", "The butt bounces as the body moves (0: the game's own motion). Clothing moves with it.", 200.f, 0.f},
    {"soft", "Bounce Softness", "How slowly it swings: higher is softer and slower.", 100.f, 50.f},
    {"settle", "Bounce Settling", "How long it keeps swinging after a move: higher swings on for longer.", 100.f, 50.f},
};
const char* const kBounceBone[2][2] = {{"sec_l_full_breast", "sec_r_full_breast"}, {"bm_l_butt", "bm_r_butt"}};

// ============================================================================================
//  Each character's choices (KastCity\bodyshape.ini)
// ============================================================================================
enum Who { JASON = 0, LUCIA = 1 };
constexpr uint32_t kJasonHash = 0x072B3FF4u, kLuciaHash = 0xD058819Fu;
struct Shape {
    float body[NC] = {};       // percent: + the "more" input, - the "less" input
    float size = 100.f;        // percent of the character's own size (never below 100)
    float face[NF] = {};       // percent of the control's range, -100 .. 100
    float fit[NFIT] = {};      // centimetres
    float bounce[4] = {0.f, 0.f, 50.f, 50.f};
    bool stand = true;         // a taller body stands on straight legs
    std::map<uint32_t, float> base;  // the character's own control values, read before anything was written
    float own = 0.f;           // the character's own size factor (0: not read yet)
};
Shape g_s[2];
int g_who = -1;                // whose body is on screen now: JASON, LUCIA, or -1 (none: another model, no game)
Shape& cur() { return g_s[g_who == JASON ? JASON : LUCIA]; }
const char* whoKey(int w) { return w == JASON ? "jason" : "lucia"; }
const char* whoName(int w) { return w == JASON ? "Jason" : "Lucia"; }
bool g_loaded = false, g_dirtySave = false;
double g_saveAt = 0;
float g_macro[2] = {};         // the Body Fat and Body Muscle rows (an average, set from the controls when a page opens)
int g_root = -1, g_groupMenu[G_COUNT] = {}, g_faceMenu = -1, g_faceSect[S_COUNT] = {}, g_fitMenu = -1, g_bounceMenu = -1;
bool g_faceDirty = true, g_fitDirty = true, g_bounceDirty = true, g_bodyDirty = true;

std::wstring iniPath() { return util::dataDir() + L"bodyshape.ini"; }

void load() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    if (!ini.load(iniPath())) return;
    for (int w = 0; w < 2; ++w) {
        Shape& s = g_s[w];
        const std::string p = std::string(whoKey(w)) + ".";
        for (int i = 0; i < NC; ++i) s.body[i] = std::min(150.f, std::max(-100.f, ini.getf(p + "body." + kControls[i].key, 0.f)));
        s.size = std::min(200.f, std::max(100.f, ini.getf(p + "size", 100.f)));
        for (int i = 0; i < NF; ++i) s.face[i] = std::min(100.f, std::max(-100.f, ini.getf(p + "face." + kFace[i].key, 0.f)));
        for (int i = 0; i < NFIT; ++i) s.fit[i] = std::min(kFitHi, std::max(kFit[i].lo, ini.getf(p + "fit." + kFit[i].key, 0.f)));
        for (int i = 0; i < 4; ++i) s.bounce[i] = std::min(kBounce[i].hi, std::max(0.f, ini.getf(p + "bounce." + kBounce[i].key, kBounce[i].def)));
        s.stand = ini.geti(p + "stand", 1) != 0;
        const float own = ini.getf(p + "own_size", 0.f);
        s.own = std::isfinite(own) && own > 0.8f && own < 1.25f ? own : 0.f;
        const std::string bp = p + "base.";
        for (const auto& kv : ini.kv) {
            if (kv.first.compare(0, bp.size(), bp) != 0) continue;
            const uint32_t id = uint32_t(strtoul(kv.first.c_str() + bp.size(), nullptr, 16));
            const float v = strtof(kv.second.c_str(), nullptr);
            if (id && std::isfinite(v) && s.base.size() < 4096) s.base[id] = std::min(kCtlMax, std::max(kCtlMin, v));
        }
    }
}

void save() {
    util::Ini ini;
    auto num = [](float v) { char b[32]; snprintf(b, sizeof b, "%g", double(v)); return std::string(b); };
    for (int w = 0; w < 2; ++w) {
        const Shape& s = g_s[w];
        const std::string p = std::string(whoKey(w)) + ".";
        for (int i = 0; i < NC; ++i) if (s.body[i] != 0) ini.set(p + "body." + kControls[i].key, num(s.body[i]));
        if (s.size != 100.f) ini.set(p + "size", num(s.size));
        for (int i = 0; i < NF; ++i) if (s.face[i] != 0) ini.set(p + "face." + kFace[i].key, num(s.face[i]));
        for (int i = 0; i < NFIT; ++i) if (s.fit[i] != 0) ini.set(p + "fit." + kFit[i].key, num(s.fit[i]));
        for (int i = 0; i < 4; ++i) if (s.bounce[i] != kBounce[i].def) ini.set(p + "bounce." + kBounce[i].key, num(s.bounce[i]));
        if (!s.stand) ini.seti(p + "stand", 0);
        if (s.own > 0) ini.set(p + "own_size", num(s.own));
        for (const auto& b : s.base) { char k[16]; snprintf(k, sizeof k, "%08X", b.first); ini.set(p + "base." + k, num(b.second)); }
    }
    if (!ini.save(iniPath(), "# KastCity Body Shape (Wardrobe > Body Shape): what you set for Jason and Lucia.\n"
                             "# base.* are the character's own body values, read before anything was changed: delete this file to start over.\n"))
        util::log("bodyshape: could not write bodyshape.ini");
}
void touch() {
    failsafe::beforeChange("Body Shape");  // 0.12.0: the lead's restore point, before their first change (a flag check after that)
    g_dirtySave = true;
    g_saveAt = util::now() + 1.0;
}

bool anyBody(const Shape& s) { for (float v : s.body) if (v != 0) return true; return false; }
bool anyFace(const Shape& s) { for (float v : s.face) if (v != 0) return true; return false; }
bool anyFit(const Shape& s) { for (float v : s.fit) if (v != 0) return true; return false; }
bool anyBounce(const Shape& s) { return s.bounce[0] > 0 || s.bounce[1] > 0; }
bool anyActive(const Shape& s) { return anyBody(s) || s.size > 100.f || anyFace(s) || anyFit(s) || anyBounce(s); }
float faceValue(int i, float pct) { return pct >= 0 ? pct / 100.f * kFace[i].hi : -pct / 100.f * kFace[i].lo; }

// ============================================================================================
//  The game (build 1.0.2.1, MSVC builds only)
// ============================================================================================
bool g_simOn = false;          // the simulator: the menu acts as if the game were there (no game access)
int g_simWho = LUCIA;
std::string g_why;             // why the body controls can't run ("" when they can)
std::string g_poseWhy;         // why face / fit / bounce / standing can't run
int g_state = 0;               // 0 not checked, 1 usable, -1 not usable

#if defined(_WIN32) && defined(_MSC_VER)
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint32_t kEntityFromId = 0x04D9FA40, kSetParam = 0x04F95310;
constexpr uint32_t kBoneIndex = 0x000746E0, kSkelUpdate = 0x04DA4DB0, kSkelPose = 0x04DA5740;
constexpr uint32_t kWorldPos = 0x04FB4F10, kWorldRot = 0x05129280;
constexpr uint32_t kCopyJob = 0x048ADB00, kPoseJob = 0x048AB3F0, kPoseJobRet = 0x048AB43B;
constexpr uint32_t kType3 = 0x0ABC3B18, kType1 = 0x099A9FE8, kType2 = 0x0A95DF30;
constexpr uint32_t kBodyDof = 0x2DEEFADD;
constexpr size_t kEcsOff = 0x9C;
struct Sig { uint32_t rva; uint8_t n; uint8_t b[24]; };
const Sig kCoreSigs[] = {
    {kEntityFromId, 16, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B}},
    {kSetParam, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58}},
};
const Sig kPoseSigs[] = {
    {kBoneIndex, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}},
    {kSkelUpdate, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81, 0xD4, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x7E, 0x4A}},
    {kWorldPos, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x68, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x50, 0x41, 0x83, 0xF8, 0xFF}},
    {kWorldRot, 16, {0x56, 0x57, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x8C, 0x24, 0x80, 0x00}},
};
// The hooked routines' first whole instructions (what the stub runs before jumping on).
const Sig kPoseRoutine = {kSkelPose, 19, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00}};
const Sig kCopyRoutine = {kCopyJob, 16, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38}};
const Sig kPoseJobRoutine = {kPoseJob, 15, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x41, 0x40}};

uintptr_t g_base = 0;

bool peek(uintptr_t a, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <class T> bool rd(uintptr_t a, T& v) { return a > 0x10000 && peek(a, &v, sizeof(T)); }
bool readable(uintptr_t a, size_t n) {
    if (a < 0x10000 || !n) return false;
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(a), &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return a + n <= reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
}
uint32_t g_imgSize = kImageSize;
bool inImage(uintptr_t a) { return a >= g_base && a < g_base + g_imgSize; }
bool sigOk(const Sig& s) {
    uint8_t now[24] = {};
    return g_base && peek(g_base + s.rva, now, s.n) && memcmp(now, s.b, s.n) == 0;
}
bool writeFloat(uintptr_t a, float v) {
    if (!readable(a, 4)) return false;
    __try {
        *reinterpret_cast<volatile float*>(a) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !rd(g_base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 || !rd(g_base + pe + 8, stamp) || !rd(g_base + pe + 0x18 + 0x38, size)) {
        g_why = "the game image can't be read";
        return false;
    }
    if (stamp != KASTCITY_GAME_BUILD || size < kImageSize) {
        g_why = "needs game build 1.0.2.1";
        return false;
    }
    g_imgSize = size;
    for (const Sig& s : kCoreSigs)
        if (!sigOk(s)) {
            g_why = "the game's body-shape routines aren't where 1.0.2.1 has them";
            util::log("bodyshape: locked: the bytes at RVA %08X don't match", s.rva);
            return false;
        }
    g_poseWhy.clear();
    for (const Sig& s : kPoseSigs)
        if (!sigOk(s)) {
            g_poseWhy = "the game's skeleton routines aren't where 1.0.2.1 has them";
            util::log("bodyshape: face, fit, bounce and standing locked: the bytes at RVA %08X don't match", s.rva);
            break;
        }
    g_state = 1;
    util::log("bodyshape: bound (image %llX)%s", (unsigned long long)g_base, g_poseWhy.empty() ? "" : "; pose features off");
    return true;
}

// ---- body controls ------------------------------------------------------------------------
std::atomic<bool> g_coreFault{false};
uintptr_t guardedEntity(uint32_t id) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uint32_t)>(g_base + kEntityFromId)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_coreFault = true;
        return 0;
    }
}
bool guardedSet(uintptr_t store, uint32_t id, float v) {
    __try {
        reinterpret_cast<void (*)(uintptr_t, uint32_t, float)>(g_base + kSetParam)(store, id, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_coreFault = true;
        return false;
    }
}
// A component of an object by its type: six candidate slots at +0x18 + type * 6, 0x1E meaning none; the slot's
// pointer is at +0xA0 + slot * 8.
uintptr_t component(uintptr_t obj, size_t type) {
    for (int k = 0; k < 6; ++k) {
        uint8_t s = 0;
        if (!rd(obj + 0x18 + type * 6 + k, s)) return 0;
        if (s != 0x1E) {
            uintptr_t v = 0;
            return rd(obj + 0xA0 + size_t(s) * 8, v) ? v : 0;
        }
    }
    return 0;
}
uintptr_t storeOf(uintptr_t ped) {
    uint32_t ecs = 0;
    if (!ped || !rd(ped + kEcsOff, ecs) || !ecs) return 0;
    const uintptr_t ent = guardedEntity(ecs);
    uint8_t t3 = 0, t1 = 0, t2 = 0;
    if (!ent || !rd(g_base + kType3, t3) || !rd(g_base + kType1, t1) || !rd(g_base + kType2, t2)) return 0;
    const uintptr_t x = component(ent, t3);
    uintptr_t obj = 0, c = 0, s = 0;
    if (!x || !rd(x + 8, obj) || !obj) return 0;
    const uintptr_t a = component(obj, t1);
    uint8_t i = 0xFF;
    if (!a || !rd(a + 0x18, c) || !c || !rd(c + 0xC0 + t2, i) || i == 0xFF || !rd(c + 0x10 + size_t(i) * 8, s)) return 0;
    return s;
}
struct Dof { uint32_t id; float value; bool has; };
void dofsOf(uintptr_t s, std::vector<Dof>& out) {
    out.clear();
    uintptr_t list = 0, frame = 0;
    uint32_t n = 0;
    if (!s || !rd(s + 0x20, list) || !rd(s + 0x50, n) || n == 0 || n > 50000) return;
    rd(s + 0x68, frame);
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t id = 0, ty = 0;
        uint16_t slot = 0;
        if (!rd(list + k * 12, id) || !rd(list + k * 12 + 4, ty) || !rd(list + k * 12 + 0xA, slot)) break;
        if (ty != kBodyDof) continue;
        Dof d{id, 0.f, false};
        if (frame) d.has = rd(frame + size_t(slot) * 4, d.value) && std::isfinite(d.value);
        out.push_back(d);
    }
}

// ---- size ---------------------------------------------------------------------------------
// The four matrices that hold the size; only the ones that look like the ped's (same place, a size pair) are written.
bool sizeSet(uintptr_t ped, float want, float* old = nullptr) {
    float pm[16];
    if (!ped || !peek(ped + 0x40, pm, sizeof pm)) return false;
    uintptr_t oa = 0, ob = 0;
    rd(ped + 0x28, oa);
    rd(ped + 0x38, ob);
    const uintptr_t mats[4] = {ped + 0x40, oa > 0x10000 ? oa + 0x160 : 0, oa > 0x10000 ? oa + 0x1E0 : 0, ob > 0x10000 ? ob + 0x50 : 0};
    bool wrote = false;
    for (int k = 0; k < 4; ++k) {
        float m[16];
        if (!mats[k] || !readable(mats[k], sizeof m) || !peek(mats[k], m, sizeof m)) continue;
        const float w1 = m[7], w2 = m[11];
        if (!std::isfinite(w1) || !std::isfinite(w2) || std::fabs(w1) > 0.3f || std::fabs(w2) > 0.3f || std::fabs(w1 - w2) > 1e-5f) continue;
        if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 1.f) continue;
        if (k == 0 && old) *old = w1;
        if (std::fabs(w1 - want) < 1e-5f) continue;
        if (writeFloat(mats[k] + 0x1C, want) && writeFloat(mats[k] + 0x2C, want)) wrote = true;
    }
    return wrote;
}
float sizeNow(uintptr_t ped) {
    float m[16];
    if (!ped || !peek(ped + 0x40, m, sizeof m) || !std::isfinite(m[7]) || std::fabs(m[7]) > 0.3f || std::fabs(m[7] - m[11]) > 1e-5f) return 0.f;
    return 1.f + m[7];
}

// ============================================================================================
//  The pose hook
// ============================================================================================
constexpr uint64_t kPoseMagic = 0x3145534F504F524Bull;     // "KROPOSE1"
constexpr uint64_t kCopyMagic = 0x3259504F434F524Bull;     // "KROCOPY2"
constexpr uint64_t kPoseJobMagic = 0x33424F4A504F524Bull;  // "KROPJOB3"
struct Hook {
    uint64_t magic;
    uint64_t target;
    void* volatile cb;          // void (*)(uintptr_t first argument), or null
    volatile LONG busy;         // threads inside the callback
    uint32_t installed;
    uint8_t saved[24];
    uint64_t tramp;             // address of tramp (for the stub's indirect call)
    RUNTIME_FUNCTION rf;
    uint8_t unwind[12];
    uint8_t stub[0x60];
    uint8_t trampCode[0x40];
};
struct HookSite { const char* what; const char* env; uint64_t magic; const Sig* sig; Hook* h; };
HookSite g_sites[3] = {
    {"pose", "KASTCITY_POSE_HOOK", kPoseMagic, &kPoseRoutine, nullptr},
    {"copy job", "KASTCITY_COPY_HOOK", kCopyMagic, &kCopyRoutine, nullptr},
    {"pose job", "KASTCITY_POSEJOB_HOOK", kPoseJobMagic, &kPoseJobRoutine, nullptr},
};
enum { H_POSE, H_COPY, H_POSEJOB };

void emit(uint8_t*& p, std::initializer_list<uint8_t> b) { for (uint8_t x : b) *p++ = x; }
void rel32(uint8_t*& p, const volatile void* target) {
    const int32_t r = int32_t(reinterpret_cast<intptr_t>(const_cast<void*>(target)) - reinterpret_cast<intptr_t>(p + 4));
    memcpy(p, &r, 4);
    p += 4;
}
// The stub: push rbx; push rsi; sub rsp,28h; mov rbx,rcx; call [tramp] (the routine's first bytes, then on into it);
// mov rsi,rax; lock inc [busy]; mov rax,[cb]; if rax: mov rcx,rbx; call rax; lock dec [busy]; mov rax,rsi; return.
// rdx, r8 and r9 reach the routine untouched (it takes no stack arguments: checked in the executable).
void buildHook(Hook* h, uintptr_t target, size_t patch, uint64_t magic) {
    memset(h, 0, sizeof *h);
    h->magic = magic;
    h->target = target;
    memcpy(h->saved, reinterpret_cast<const void*>(target), patch);
    uint8_t* t = h->trampCode;
    memcpy(t, h->saved, patch);
    t += patch;
    emit(t, {0xFF, 0x25, 0, 0, 0, 0});
    const uint64_t back = target + patch;
    memcpy(t, &back, 8);
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);
    uint8_t* p = h->stub;
    emit(p, {0x53, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCB});
    emit(p, {0xFF, 0x15});
    rel32(p, &h->tramp);
    emit(p, {0x48, 0x89, 0xC6, 0xF0, 0xFF, 0x05});
    rel32(p, &h->busy);
    emit(p, {0x48, 0x8B, 0x05});
    rel32(p, &h->cb);
    emit(p, {0x48, 0x85, 0xC0, 0x74, 0x05, 0x48, 0x89, 0xD9, 0xFF, 0xD0});
    emit(p, {0xF0, 0xFF, 0x0D});
    rel32(p, &h->busy);
    emit(p, {0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x28, 0x5E, 0x5B, 0xC3});
    // unwind data (push rbx, push rsi, sub rsp 28h), so the system and RtlVirtualUnwind can walk through the stub
    const uint8_t uw[12] = {0x01, 0x06, 0x03, 0x00, 0x06, 0x42, 0x02, 0x60, 0x01, 0x30, 0x00, 0x00};
    memcpy(h->unwind, uw, sizeof uw);
    const auto base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(h->unwind) - base);
}
// Writes n bytes over code while every other thread is held, and only if none of them is inside the first `guard`
// bytes. Nothing in the held part allocates or takes a lock. Returns the threads held, or -1/-2/-3.
int patchCode(uintptr_t target, const uint8_t* bytes, size_t n, size_t guard) {
    HANDLE th[1024];
    char held[1024] = {};
    int count = 0;
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te))
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && count < 1024)
                if (HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID)) th[count++] = h;
        } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    int result = 0;
    for (int i = 0; i < count; ++i) held[i] = SuspendThread(th[i]) != DWORD(-1);
    for (int i = 0; i < count && result == 0; ++i) {
        if (!held[i]) continue;
        CONTEXT c;
        c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(th[i], &c) && c.Rip >= target && c.Rip < target + guard) result = -2;
    }
    if (result == 0) {
        DWORD old = 0;
        if (VirtualProtect(reinterpret_cast<void*>(target), n, PAGE_EXECUTE_READWRITE, &old)) {
            memcpy(reinterpret_cast<void*>(target), bytes, n);
            VirtualProtect(reinterpret_cast<void*>(target), n, old, &old);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), n);
            result = 1;
        } else
            result = -3;
    }
    for (int i = 0; i < count; ++i) {
        if (held[i]) ResumeThread(th[i]);
        CloseHandle(th[i]);
    }
    return result == 1 ? count : result;
}
// A stub put in place by an earlier KastCity in this game (before an Insert reload): found by its address, kept in
// the process environment.
Hook* findHook(const HookSite& s) {
    char v[40] = {};
    if (!GetEnvironmentVariableA(s.env, v, sizeof v)) return nullptr;
    const auto a = uintptr_t(_strtoui64(v, nullptr, 16));
    Hook probe{};
    if (a < 0x10000 || !readable(a, sizeof(Hook)) || !peek(a, &probe, sizeof probe) || probe.magic != s.magic || probe.target != g_base + s.sig->rva)
        return nullptr;
    return reinterpret_cast<Hook*>(a);
}
// Our jump: jmp [rip+0] to the stub, the rest nops.
void jumpBytes(const Hook* h, uint8_t* out, size_t n) {
    memset(out, 0x90, n);
    out[0] = 0xFF, out[1] = 0x25;
    out[2] = out[3] = out[4] = out[5] = 0;
    const uint64_t to = reinterpret_cast<uint64_t>(h->stub);
    memcpy(out + 6, &to, 8);
}
// "" or why not.
std::string installHook(int which) {
    HookSite& s = g_sites[which];
    if (!s.h) s.h = findHook(s);
    const uintptr_t target = g_base + s.sig->rva;
    if (s.h && s.h->installed) {
        uint8_t want[24], now[24] = {};
        jumpBytes(s.h, want, s.sig->n);
        if (peek(target, now, s.sig->n) && memcmp(now, want, s.sig->n) == 0) return "";
        return std::string("the game's ") + s.what + " routine was changed by something else";
    }
    if (!sigOk(*s.sig)) return std::string("the game's ") + s.what + " routine isn't what 1.0.2.1 has (another mod may hook it)";
    if (!s.h) {
        auto* h = static_cast<Hook*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!h) return "no memory for the stub";
        buildHook(h, target, s.sig->n, s.magic);
        FlushInstructionCache(GetCurrentProcess(), h, 0x1000);
        if (!RtlAddFunctionTable(&h->rf, 1, reinterpret_cast<DWORD64>(h))) util::log("bodyshape: %s stub: unwind data not registered (continuing)", s.what);
        char v[40];
        snprintf(v, sizeof v, "%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
        SetEnvironmentVariableA(s.env, v);
        s.h = h;
    }
    uint8_t jmp[24];
    jumpBytes(s.h, jmp, s.sig->n);
    int r = -2;
    for (int tries = 0; tries < 20 && r == -2; ++tries) r = patchCode(target, jmp, s.sig->n, s.sig->n);
    if (r < 0) return r == -1 ? "could not list the game's threads" : r == -2 ? "a game thread stayed inside the routine" : "the game's code can't be changed";
    s.h->installed = 1;
    util::log("bodyshape: %s hook in place at %p (stub %p, %d threads held for the write)", s.what, reinterpret_cast<void*>(target), static_cast<void*>(s.h->stub), r);
    return "";
}
void attach(int which, void (*cb)(uintptr_t)) {
    Hook* h = g_sites[which].h;
    if (h && h->installed) InterlockedExchangePointer(&h->cb, reinterpret_cast<void*>(cb));
}
void detachAll(bool wait) {
    for (HookSite& s : g_sites) {
        if (!s.h) s.h = findHook(s);
        if (s.h) InterlockedExchangePointer(&s.h->cb, nullptr);
    }
    if (!wait) return;
    for (HookSite& s : g_sites)
        if (s.h)
            for (int i = 0; i < 2000 && s.h->busy > 0; ++i) Sleep(1);
}

// ---- the skeleton ---------------------------------------------------------------------------
// A skeleton object: +0 the pose buffer (48 bytes per slot: rotation, translation, scale; locals for n slots, then the
// root and the object-space transforms, then the bone -> slot table), +0x1D0 bones of the rig, +0x1D4 all bones,
// +0x1D8 posed slots.
struct Skel {
    uintptr_t obj = 0, buf = 0;
    int n = 0;
    uint32_t count = 0, n0 = 0;
    uintptr_t slotTab() const { return buf + size_t(2 * n + 1) * 48; }
};
uintptr_t guardedGetter(uintptr_t fn, uintptr_t ctx) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uintptr_t)>(fn)(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
bool openSkel(uintptr_t ped, Skel& s) {
    s = {};
    uintptr_t vt = 0, fn = 0, parts = 0;
    if (!ped || !rd(ped, vt) || !inImage(vt) || !rd(vt + 0xA8, fn) || !inImage(fn)) return false;
    const uintptr_t obj = guardedGetter(fn, ped);
    int32_t n = 0;
    uint32_t p = 0;
    if (obj < 0x10000 || !rd(obj, s.buf) || !rd(obj + 0x14, p) || !rd(obj + 0x1D0, s.n0) || !rd(obj + 0x1D4, s.count) || !rd(obj + 0x1D8, n)) return false;
    (void)parts;
    if (n <= 0 || n > 2048 || s.count == 0 || s.count > 4096 || p == 0 || p > 48 || s.n0 > s.count) return false;
    s.n = n;
    if (!readable(s.buf, size_t(2 * n + 1) * 48 + size_t(s.count) * 4)) return false;
    s.obj = obj;
    return true;
}
int boneIndex(uintptr_t skel, const char* name) {
    int ix = -1;
    const uint32_t id = util::joaat(name);
    __try {
        if (!reinterpret_cast<bool (*)(uintptr_t, uint32_t, int*)>(g_base + kBoneIndex)(skel, id, &ix)) ix = -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ix = -1;
    }
    return ix;
}
int slotOf(const Skel& s, int bone) {
    int16_t slot = -1;
    if (bone < 0 || bone >= int(s.count) || !rd(s.slotTab() + size_t(bone) * 2, slot) || slot < 0 || slot >= s.n) return -1;
    return slot;
}
int parentOf(const Skel& s, int bone) {
    int16_t parent = -1;
    if (bone < 0) return -1;
    if (bone < int(s.n0)) {
        uintptr_t sd = 0, par0 = 0;
        if (rd(s.obj + 0x18, sd) && sd > 0x10000 && rd(sd + 0x40, par0) && par0 > 0x10000) rd(par0 + size_t(bone) * 2, parent);
    } else {
        uintptr_t par1 = 0;
        if (rd(s.obj + 0x198, par1) && par1 > 0x10000) rd(par1 + size_t(bone - s.n0) * 2, parent);
    }
    return parent;
}
struct alignas(16) V4 { float x = 0, y = 0, z = 0, w = 0; };
bool worldPos(uintptr_t skel, int bone, float* o) {
    V4 v;
    if (bone < 0) return false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, V4*, int)>(g_base + kWorldPos)(skel, &v, bone);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z)) return false;
    o[0] = v.x, o[1] = v.y, o[2] = v.z;
    return true;
}
bool worldRot(uintptr_t skel, int bone, float* q) {
    V4 v;
    if (bone < 0) return false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, V4*, int)>(g_base + kWorldRot)(skel, &v, bone);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!std::isfinite(v.x + v.y + v.z + v.w)) return false;
    q[0] = v.x, q[1] = v.y, q[2] = v.z, q[3] = v.w;
    return true;
}
inline void qrot(const float* q, const float* v, float* o) {
    const float tx = 2 * (q[1] * v[2] - q[2] * v[1]), ty = 2 * (q[2] * v[0] - q[0] * v[2]), tz = 2 * (q[0] * v[1] - q[1] * v[0]);
    const float x = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    const float y = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    const float z = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
    o[0] = x, o[1] = y, o[2] = z;
}
inline void qmul(const float* a, const float* b, float* o) {
    const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    o[0] = x, o[1] = y, o[2] = z, o[3] = w;
}
inline float vlen(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
inline void arc(const float* a, const float* b, float* q) {  // the shortest turn taking direction a to direction b
    const float la = vlen(a), lb = vlen(b);
    q[0] = q[1] = q[2] = 0, q[3] = 1;
    if (la < 1e-5f || lb < 1e-5f) return;
    const float ua[3] = {a[0] / la, a[1] / la, a[2] / la}, ub[3] = {b[0] / lb, b[1] / lb, b[2] / lb};
    const float d = ua[0] * ub[0] + ua[1] * ub[1] + ua[2] * ub[2];
    if (d < -0.999f) return;
    const float c[4] = {ua[1] * ub[2] - ua[2] * ub[1], ua[2] * ub[0] - ua[0] * ub[2], ua[0] * ub[1] - ua[1] * ub[0], 1 + d};
    const float n = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2] + c[3] * c[3]);
    if (n < 1e-6f) return;
    for (int i = 0; i < 4; ++i) q[i] = c[i] / n;
}
using UpdateFn = void (*)(uintptr_t);

// Sets are bound on the UI fiber and read by whichever game thread poses the skeleton. Three of each rotate and a set
// is rebound at most every 100 ms, so a set a pose thread still reads is never the one being filled.
template <class T> struct Ring {
    T sets[3];
    std::atomic<T*> live{nullptr};
    int next = 0;
    double boundAt = -1;
    T* fresh() { T* s = &sets[next]; next = (next + 1) % 3; *s = T{}; return s; }
};

// ---- face shape -----------------------------------------------------------------------------
struct FaceEnt { int slot = -1, bone = -1; float t[3] = {0, 0, 0}, s[3] = {1, 1, 1}, lt[3] = {}, bt[3] = {}, ls[3] = {}, bs[3] = {1, 1, 1}; bool seen = false; };
struct FaceSet { uintptr_t skel = 0; int n = 0, slots = 0; FaceEnt e[40]; };
Ring<FaceSet> g_face;
void facePose(uintptr_t skel) {
    FaceSet* S = g_face.live.load(std::memory_order_acquire);
    if (!S || S->skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    if (!buf || n != S->slots) return;
    for (int i = 0; i < S->n; ++i) {
        FaceEnt& e = S->e[i];
        if (e.slot < 0 || e.slot >= n) continue;
        float* d = reinterpret_cast<float*>(buf + size_t(e.slot) * 48);
        if (!e.seen || d[4] != e.lt[0] || d[5] != e.lt[1] || d[6] != e.lt[2]) e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];  // the game's own value
        if (!e.seen || d[8] != e.ls[0] || d[9] != e.ls[1] || d[10] != e.ls[2]) e.bs[0] = d[8], e.bs[1] = d[9], e.bs[2] = d[10];
        const float nt[3] = {e.bt[0] + e.t[0], e.bt[1] + e.t[1], e.bt[2] + e.t[2]};
        const float ns[3] = {e.bs[0] * e.s[0], e.bs[1] * e.s[1], e.bs[2] * e.s[2]};
        if (!std::isfinite(nt[0] + nt[1] + nt[2] + ns[0] + ns[1] + ns[2])) continue;
        d[4] = nt[0], d[5] = nt[1], d[6] = nt[2];
        d[8] = ns[0], d[9] = ns[1], d[10] = ns[2];
        memcpy(e.lt, nt, 12), memcpy(e.ls, ns, 12);
        e.seen = true;
    }
    reinterpret_cast<UpdateFn>(g_base + kSkelUpdate)(skel);
}
// (Re)binds the face offsets to the player's skeleton; false when none could be bound.
bool faceBind(uintptr_t ped, const Shape& sh) {
    if (!anyFace(sh)) { g_face.live.store(nullptr, std::memory_order_release); return true; }
    Skel s;
    if (!openSkel(ped, s)) return false;
    auto idx = [&](const char* nm) { return boneIndex(s.obj, nm); };
    float el[3], er[3], hd[3], nk[3];
    if (!worldPos(s.obj, idx("fb_l_eyeball"), el) || !worldPos(s.obj, idx("fb_r_eyeball"), er) || !worldPos(s.obj, idx("skel_head"), hd) ||
        !worldPos(s.obj, idx("skel_neck1"), nk))
        return false;
    auto norm = [](float* v) {
        const float l = vlen(v);
        if (!(l > 1e-6f)) return false;
        v[0] /= l, v[1] /= l, v[2] /= l;
        return true;
    };
    // the head's own directions in the world right now: side (to the left), up, forward
    float side[3] = {el[0] - er[0], el[1] - er[1], el[2] - er[2]}, up[3] = {hd[0] - nk[0], hd[1] - nk[1], hd[2] - nk[2]};
    if (!norm(side)) return false;
    const float du = up[0] * side[0] + up[1] * side[1] + up[2] * side[2];
    for (int i = 0; i < 3; ++i) up[i] -= side[i] * du;
    if (!norm(up)) return false;
    float fwd[3] = {side[1] * up[2] - side[2] * up[1], side[2] * up[0] - side[0] * up[2], side[0] * up[1] - side[1] * up[0]};
    const float em[3] = {(el[0] + er[0]) / 2 - hd[0], (el[1] + er[1]) / 2 - hd[1], (el[2] + er[2]) / 2 - hd[2]};
    if (fwd[0] * em[0] + fwd[1] * em[1] + fwd[2] * em[2] < 0) fwd[0] = -fwd[0], fwd[1] = -fwd[1], fwd[2] = -fwd[2];
    const float* dir[3] = {side, up, fwd};
    FaceSet* live = g_face.live.load();
    FaceSet* S = g_face.fresh();
    S->skel = s.obj, S->slots = s.n;
    auto entry = [&](const char* bone) -> FaceEnt* {
        const int b = idx(bone), slot = slotOf(s, b);
        if (slot < 0) return nullptr;
        for (int i = 0; i < S->n; ++i)
            if (S->e[i].slot == slot) return &S->e[i];
        if (S->n >= 40) return nullptr;
        FaceEnt& e = S->e[S->n++];
        e.slot = slot, e.bone = b;
        if (live && live->skel == S->skel)  // what is known of the game's own values carries over
            for (int i = 0; i < live->n; ++i)
                if (live->e[i].slot == slot && live->e[i].seen) {
                    memcpy(e.lt, live->e[i].lt, 12), memcpy(e.bt, live->e[i].bt, 12), memcpy(e.ls, live->e[i].ls, 12), memcpy(e.bs, live->e[i].bs, 12);
                    e.seen = true;
                }
        return &e;
    };
    for (int c = 0; c < NF; ++c) {
        const float v = std::min(kFace[c].hi, std::max(kFace[c].lo, faceValue(c, sh.face[c])));
        for (int k = 0; k < 2; ++k) {
            if (!kFace[c].bone[k]) continue;
            FaceEnt* e = entry(kFace[c].bone[k]);
            if (!e || v == 0) continue;
            const int kind = kFace[c].kind;
            if (kind == F_ALL) {
                for (float& x : e->s) x *= 1.f + v;
            } else if (kind <= F_FWD) {  // scale along the bone axis closest to the head's side / up / forward
                float q[4];
                if (!worldRot(s.obj, e->bone, q)) continue;
                int best = 0;
                float bd = -1;
                for (int a = 0; a < 3; ++a) {
                    const float ax[3] = {a == 0 ? 1.f : 0.f, a == 1 ? 1.f : 0.f, a == 2 ? 1.f : 0.f};
                    float w[3];
                    qrot(q, ax, w);
                    const float d = std::fabs(w[0] * dir[kind][0] + w[1] * dir[kind][1] + w[2] * dir[kind][2]);
                    if (d > bd) bd = d, best = a;
                }
                e->s[best] *= 1.f + v;
            } else {  // move: the head's direction, turned into the parent bone's space
                float q[4];
                if (!worldRot(s.obj, parentOf(s, e->bone), q)) continue;
                const float* want = dir[kind == F_MBACK ? 2 : kind - F_MSIDE];
                const float sg = (kind == F_MSIDE && k == 1) || kind == F_MBACK ? -1.f : 1.f;
                const float wv[3] = {want[0] * v * sg, want[1] * v * sg, want[2] * v * sg};
                const float qc[4] = {-q[0], -q[1], -q[2], q[3]};
                float lv[3];
                qrot(qc, wv, lv);
                if (!std::isfinite(lv[0] + lv[1] + lv[2])) continue;
                for (int i = 0; i < 3; ++i) e->t[i] += lv[i];
            }
        }
    }
    g_face.live.store(S, std::memory_order_release);
    return true;
}

// ---- bounce -----------------------------------------------------------------------------------
struct BounceEnt { int slot = -1, pslot = -1, grp = 0, side = 0; float bt[3] = {}, lt[3] = {}, x[3] = {}, v[3] = {}; bool seen = false, init = false; };
struct BounceSet { uintptr_t skel = 0; int n = 0, slots = 0; float amt[2] = {}, k = 0, c = 0; int64_t last = 0; BounceEnt e[4]; };
Ring<BounceSet> g_bounce;
constexpr float kBounceMax = 0.05f;  // metres a bone may leave its place
// This pass's swing per spring (left / right breast, left / right butt), in object space: the clothes over them get the
// same push. Written by the bounce and read by the fit in the same pass, on the thread posing the player's skeleton.
// (Plain globals, not thread_local: larp redirects the game's thread-local storage.)
float g_swing[4][3];
std::atomic<uintptr_t> g_swingSkel{0};
void bouncePose(uintptr_t skel) {
    BounceSet* S = g_bounce.live.load(std::memory_order_acquire);
    if (g_swingSkel.load(std::memory_order_relaxed) == skel) g_swingSkel.store(0, std::memory_order_relaxed);
    if (!S || S->skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    if (!buf || n != S->slots) return;
    static double qpf = 0;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (qpf == 0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        qpf = double(f.QuadPart);
    }
    double dt = S->last ? double(now.QuadPart - S->last) / qpf : 0;
    const bool fresh = dt <= 0 || dt > 0.25;    // first pass, or the game stood still (pause, loading): from rest
    const bool again = !fresh && dt < 0.002;    // a second pass in the same frame: no time passes
    if (!again) S->last = now.QuadPart;
    dt = again ? 0 : std::min(dt, 1.0 / 30);
    const auto upd = reinterpret_cast<UpdateFn>(g_base + kSkelUpdate);
    upd(skel);  // this pose's object-space transforms (the parents' places are read from them)
    bool wrote = false;
    memset(g_swing, 0, sizeof g_swing);
    for (int i = 0; i < S->n; ++i) {
        BounceEnt& e = S->e[i];
        if (e.slot < 0 || e.slot >= n || e.pslot < 0 || e.pslot >= n) continue;
        float* d = reinterpret_cast<float*>(buf + size_t(e.slot) * 48);
        const float* P = reinterpret_cast<const float*>(buf + size_t(n + 1 + e.pslot) * 48);
        if (!e.seen || d[4] != e.lt[0] || d[5] != e.lt[1] || d[6] != e.lt[2]) e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];
        const float sv[3] = {e.bt[0] * P[8], e.bt[1] * P[9], e.bt[2] * P[10]};
        float r[3];
        qrot(P, sv, r);
        const float pt[3] = {P[4] + r[0], P[5] + r[1], P[6] + r[2]};  // where the animation puts it
        if (!std::isfinite(pt[0] + pt[1] + pt[2])) continue;
        const float dx = e.x[0] - pt[0], dy = e.x[1] - pt[1], dz = e.x[2] - pt[2];
        if (fresh || !e.init || dx * dx + dy * dy + dz * dz > 0.09f) {
            memcpy(e.x, pt, 12);
            e.v[0] = e.v[1] = e.v[2] = 0;
            e.init = true;
        }
        const int steps = again ? 0 : std::max(1, int(std::ceil(dt * 240.0)));
        const float h = steps ? float(dt / steps) : 0.f;
        for (int st = 0; st < steps; ++st)
            for (int a = 0; a < 3; ++a) {
                e.v[a] += (-S->k * (e.x[a] - pt[a]) - S->c * e.v[a]) * h;
                e.x[a] += e.v[a] * h;
            }
        float off[3] = {(e.x[0] - pt[0]) * S->amt[e.grp], (e.x[1] - pt[1]) * S->amt[e.grp], (e.x[2] - pt[2]) * S->amt[e.grp]};
        float len = vlen(off);
        if (!std::isfinite(len)) { e.init = false; continue; }
        if (len > kBounceMax) for (float& o : off) o *= kBounceMax / len;
        memcpy(g_swing[(e.grp * 2 + e.side) & 3], off, 12);
        const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
        float lo[3];
        qrot(qc, off, lo);
        for (int a = 0; a < 3; ++a) lo[a] = std::fabs(P[8 + a]) > 1e-3f ? lo[a] / P[8 + a] : 0.f;
        const float nt[3] = {e.bt[0] + lo[0], e.bt[1] + lo[1], e.bt[2] + lo[2]};
        if (!std::isfinite(nt[0] + nt[1] + nt[2])) continue;
        d[4] = nt[0], d[5] = nt[1], d[6] = nt[2];
        memcpy(e.lt, nt, 12);
        e.seen = true;
        wrote = true;
    }
    g_swingSkel.store(skel, std::memory_order_relaxed);
    if (wrote) upd(skel);
}
bool bounceBind(uintptr_t ped, const Shape& sh) {
    if (!anyBounce(sh)) { g_bounce.live.store(nullptr, std::memory_order_release); return true; }
    Skel s;
    if (!openSkel(ped, s)) return false;
    BounceSet* live = g_bounce.live.load();
    BounceSet* S = g_bounce.fresh();
    S->skel = s.obj, S->slots = s.n;
    S->amt[0] = std::min(2.f, std::max(0.f, sh.bounce[0] / 100.f)), S->amt[1] = std::min(2.f, std::max(0.f, sh.bounce[1] / 100.f));
    const float hz = 6.0f - 3.5f * std::min(1.f, std::max(0.f, sh.bounce[2] / 100.f));      // softer: slower
    const float zeta = 0.45f - 0.37f * std::min(1.f, std::max(0.f, sh.bounce[3] / 100.f));  // settling: swings on
    const float w = 6.2831853f * hz;
    S->k = w * w, S->c = 2.f * zeta * w;
    for (int g = 0; g < 2; ++g)
        for (int k = 0; k < 2 && S->amt[g] > 0; ++k) {
            const int b = boneIndex(s.obj, kBounceBone[g][k]);
            const int sl = slotOf(s, b), ps = b >= 0 ? slotOf(s, parentOf(s, b)) : -1;
            if (sl < 0 || ps < 0) continue;
            BounceEnt& e = S->e[S->n++];
            e.slot = sl, e.pslot = ps, e.grp = g, e.side = k;
            if (live && live->skel == S->skel)  // the swing carries over
                for (int i = 0; i < live->n; ++i)
                    if (live->e[i].slot == sl) e = live->e[i], e.grp = g, e.side = k, e.pslot = ps;
        }
    g_bounce.live.store(S, std::memory_order_release);
    return true;
}

// ---- clothes fit ------------------------------------------------------------------------------
struct FitEnt { int slot = -1, grp = 0, pslot = -1, follow = -1; float fw = 0, bt[3] = {}, lt[3] = {}; bool seen = false; };
struct FitSet { uintptr_t skel = 0; int n = 0, slots = 0; float off[NFIT] = {}; FitEnt e[NFB]; };
Ring<FitSet> g_fit;
// Which bounce spring a garment bone lies over (0/1 breasts, 2/3 butt; -1 none), and how much of its swing it takes.
int followOf(const char* name, float& w) {
    const std::string s = name;
    auto has = [&](const char* k) { return s.find(k) != std::string::npos; };
    w = 1.f;
    if (has("gm_bra_l_")) return 0;
    if (has("gm_bra_r_")) return 1;
    if (has("thighbutt")) return has("_l_thighbutt") ? 2 : 3;
    w = 0.6f;
    if (has("spine4_lf") || has("spine5_lf")) return 0;
    if (has("spine4_rf") || has("spine5_rf")) return 1;
    if (has("pelvis_lb") || has("gm_u01_l_thigh01_cb") || has("gm_l01_l_thigh01_cb")) return 2;
    if (has("pelvis_rb") || has("gm_u01_r_thigh01_cb") || has("gm_l01_r_thigh01_cb")) return 3;
    return -1;
}
void fitPose(uintptr_t skel) {
    FitSet* S = g_fit.live.load(std::memory_order_acquire);
    if (!S || S->skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    if (!buf || n != S->slots) return;
    const bool swing = g_swingSkel.load(std::memory_order_relaxed) == skel;  // g_swing is of this pass
    bool wrote = false;
    for (int i = 0; i < S->n; ++i) {
        FitEnt& e = S->e[i];
        if (e.slot < 0 || e.slot >= n) continue;
        float jl[3] = {0, 0, 0};  // the swing of the body under this bone, in its parent's space
        if (swing && e.follow >= 0 && e.pslot >= 0 && e.pslot < n) {
            const float* P = reinterpret_cast<const float*>(buf + size_t(n + 1 + e.pslot) * 48);
            const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
            const float wo[3] = {g_swing[e.follow][0] * e.fw, g_swing[e.follow][1] * e.fw, g_swing[e.follow][2] * e.fw};
            qrot(qc, wo, jl);
            for (int a = 0; a < 3; ++a) jl[a] = std::fabs(P[8 + a]) > 1e-3f ? jl[a] / P[8 + a] : 0.f;
            if (!std::isfinite(jl[0] + jl[1] + jl[2])) jl[0] = jl[1] = jl[2] = 0;
        }
        float* d = reinterpret_cast<float*>(buf + size_t(e.slot) * 48);
        if (!e.seen || d[4] != e.lt[0] || d[5] != e.lt[1] || d[6] != e.lt[2]) e.bt[0] = d[4], e.bt[1] = d[5], e.bt[2] = d[6];
        if (e.grp >= kFitAxial) {  // longer along its own line; the arm length is shared by upper arm and forearm
            const float al = vlen(e.bt);
            const float ao = std::max(0.f, S->off[e.grp]) * (e.grp == 7 ? 0.5f : 1.f);
            if (!std::isfinite(al) || al < 0.01f) continue;
            const float k = 1.f + ao / al;
            const float at[3] = {e.bt[0] * k, e.bt[1] * k, e.bt[2] * k};
            d[4] = at[0], d[5] = at[1], d[6] = at[2];
            memcpy(e.lt, at, 12);
            e.seen = wrote = true;
            continue;
        }
        // outward: away from the body bone's own line (its x axis runs along the bone)
        const float len = std::sqrt(e.bt[1] * e.bt[1] + e.bt[2] * e.bt[2]);
        if (!std::isfinite(len)) continue;
        float o = len < 0.01f ? 0.f : S->off[e.grp];
        if (o < -len * 0.8f) o = -len * 0.8f;  // never through the bone
        const float ul = len < 0.01f ? 1.f : len;
        const float nt[3] = {e.bt[0] + jl[0], e.bt[1] + e.bt[1] / ul * o + jl[1], e.bt[2] + e.bt[2] / ul * o + jl[2]};
        d[4] = nt[0], d[5] = nt[1], d[6] = nt[2];
        memcpy(e.lt, nt, 12);
        e.seen = wrote = true;
    }
    if (wrote) reinterpret_cast<UpdateFn>(g_base + kSkelUpdate)(skel);
}
bool fitBind(uintptr_t ped, const Shape& sh) {
    if (!anyFit(sh) && !anyBounce(sh)) { g_fit.live.store(nullptr, std::memory_order_release); return true; }
    Skel s;
    if (!openSkel(ped, s)) return false;
    FitSet* live = g_fit.live.load();
    FitSet* S = g_fit.fresh();
    S->skel = s.obj, S->slots = s.n;
    for (int c = 0; c < NFIT; ++c) S->off[c] = std::min(kFitHi, std::max(kFit[c].lo, sh.fit[c])) * 0.01f;
    for (const FitBone& b : kFitBones) {
        float fw = 0;
        int follow = followOf(b.name, fw);
        if (follow >= 0 && sh.bounce[follow / 2] <= 0) follow = -1;
        if (S->off[b.grp] == 0 && follow < 0) continue;
        const int bi = boneIndex(s.obj, b.name), slot = slotOf(s, bi);
        if (slot < 0) continue;
        int pslot = -1;
        if (follow >= 0 && (pslot = slotOf(s, parentOf(s, bi))) < 0) follow = -1;
        if (S->off[b.grp] == 0 && follow < 0) continue;
        FitEnt& e = S->e[S->n++];
        if (live && live->skel == S->skel)
            for (int i = 0; i < live->n; ++i)
                if (live->e[i].slot == slot) e = live->e[i];
        e.slot = slot, e.grp = b.grp, e.pslot = pslot, e.follow = follow, e.fw = fw;
    }
    g_fit.live.store(S, std::memory_order_release);
    return true;
}

// ---- standing height ----------------------------------------------------------------------------
// The game holds the hips at the rig's own height whatever size the body has, so a bigger body stands on bent knees.
// The root is lifted by the share its legs are longer by, the legs are straightened so the feet stay where they were,
// and the lift goes into the frame the skeleton was posed from and its copies (hair, lashes and cloth are worked out
// from those).
std::atomic<uintptr_t> g_hlSkel{0};
std::atomic<int> g_hlSlot{-1};
std::atomic<float> g_hlOff{0};       // share of the hip height to lift by; 0 = off
int g_hlLeg[2][3] = {{-1, -1, -1}, {-1, -1, -1}};  // thigh, calf, foot slots (written before g_hlSkel)
float g_hlLast[3] = {};
bool g_hlSeen = false;
std::atomic<uintptr_t> g_hlOwner{0}, g_hlMap{0};
std::atomic<float> g_hlNow{0};       // the lift of the last pass (metres)
uintptr_t g_hlWork[32] = {};         // working frames: the ones the skeleton was posed from
std::atomic<int> g_hlWorkN{0};
std::atomic<uintptr_t> g_hlState{0};
constexpr float kHlRate = 0.003f;    // metres the lift may change per pass
struct HlFr { uintptr_t f; float z, lift; };
HlFr g_hlFr[16] = {};
int g_hlFrNext = 0;
std::atomic_flag g_hlLock = ATOMIC_FLAG_INIT;
struct HlLock {
    HlLock() { while (g_hlLock.test_and_set(std::memory_order_acquire)) _mm_pause(); }
    ~HlLock() { g_hlLock.clear(std::memory_order_release); }
};
inline bool hlIsWork(uintptr_t f) {
    const int n = std::min(g_hlWorkN.load(std::memory_order_acquire), 32);
    for (int i = 0; i < n; ++i)
        if (g_hlWork[i] == f) return true;
    return false;
}
inline void hlNoteWork(uintptr_t f) {
    if (hlIsWork(f)) return;
    const int n = g_hlWorkN.load(std::memory_order_relaxed);
    if (n < 32) {
        g_hlWork[n] = f;
        g_hlWorkN.store(n + 1, std::memory_order_release);
    }
}
inline float hlFrGet(uintptr_t f, float z) {  // lock held: the lift a frame holds (0: none, or its height isn't ours)
    for (const HlFr& e : g_hlFr)
        if (e.f == f) return memcmp(&e.z, &z, 4) == 0 ? e.lift : 0.f;
    return 0;
}
inline void hlFrSet(uintptr_t f, float z, float lift) {
    for (HlFr& e : g_hlFr)
        if (e.f == f) { e.z = z, e.lift = lift; return; }
    g_hlFr[g_hlFrNext] = {f, z, lift};
    g_hlFrNext = (g_hlFrNext + 1) % 16;
}
inline float* hlFrameZ(uintptr_t frame, uintptr_t map, size_t lim) {  // the root's height in a frame, or null
    if (frame < 0x10000 || map < 0x10000 || (frame & 3)) return nullptr;
    const uint16_t ix = *reinterpret_cast<const uint16_t*>(map);
    if (ix == 0xFFFF || (lim && size_t(ix & 0x7FFF) * 4 + 12 > lim)) return nullptr;
    return reinterpret_cast<float*>(frame + size_t(ix & 0x7FFF) * 4) + 2;
}
// The frame this skeleton was posed from: the pose job holds it in rsi and the bone -> frame map in rdi across the call
// at 0x048AB43B; they're read back by unwinding out of the stub. Nothing unless the caller is exactly that call.
bool hlJobFrame(uintptr_t skel, uintptr_t& frame, uintptr_t& map) {
    const Hook* h = g_sites[H_POSE].h;
    if (!h) return false;
    const uintptr_t ret = g_base + kPoseJobRet;
    const uintptr_t s0 = reinterpret_cast<uintptr_t>(h->stub), s1 = s0 + sizeof h->stub;
    CONTEXT c;
    RtlCaptureContext(&c);
    for (int i = 0; i < 10; ++i) {
        const bool inStub = c.Rip >= s0 && c.Rip < s1;
        DWORD64 base = 0;
        PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        if (!rf) return false;
        void* hd = nullptr;
        DWORD64 ef = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, rf, &c, &hd, &ef, nullptr);
        if (inStub) {
            if (c.Rip != ret || c.Rbx != skel) return false;
            frame = uintptr_t(c.Rsi);
            map = uintptr_t(c.Rdi);
            return frame > 0x10000 && map > 0x10000 && (frame & 15) == 0;
        }
    }
    return false;
}
// After the game's pose job: which character's jobs are the player's.
void hlPoseJob(uintptr_t job) {
    if (g_hlOff.load(std::memory_order_relaxed) == 0) return;
    const uintptr_t skel = *reinterpret_cast<const uintptr_t*>(job + 0x30);
    if (!skel || skel != g_hlSkel.load(std::memory_order_acquire)) return;
    g_hlMap.store(*reinterpret_cast<const uintptr_t*>(job + 0x38), std::memory_order_relaxed);
    g_hlOwner.store(*reinterpret_cast<const uintptr_t*>(job + 0x40), std::memory_order_relaxed);
}
// After one of the game's frame copies: a copy of the player's frame carries the lift (the input the movement works
// from never does: lifting that sank the body into the ground).
void hlCopyJob(uintptr_t job) {
    if (g_hlOff.load(std::memory_order_relaxed) == 0) return;
    const uintptr_t owner = *reinterpret_cast<const uintptr_t*>(job + 0x58);
    if (owner < 0x10000 || owner != g_hlOwner.load(std::memory_order_relaxed)) return;
    if (!*reinterpret_cast<const uint8_t*>(job + 0x40)) return;  // another layout: not a plain copy
    const uintptr_t to = *reinterpret_cast<const uintptr_t*>(job + 0x28), from = *reinterpret_cast<const uintptr_t*>(job + 0x30);
    const uintptr_t map = g_hlMap.load(std::memory_order_relaxed);
    const size_t lim = *reinterpret_cast<const uint32_t*>(job + 0x50);
    float* zt = hlFrameZ(to, map, lim);
    const float* zf = hlFrameZ(from, map, lim);
    if (!zt || !zf || lim < 16) return;
    const float lift = g_hlNow.load(std::memory_order_relaxed);
    const float vt = *zt, vf = *zf;
    int role = 1;  // 1 output, 2 stored state, 3 input
    if (hlIsWork(to)) {
        role = 3;
        g_hlState.store(from, std::memory_order_relaxed);
    } else if (to == g_hlState.load(std::memory_order_relaxed))
        role = 2;
    if (role == 3) {  // the input never carries a lift: when the stored state still holds ours, it comes out
        float had = 0;
        if (memcmp(&vt, &vf, 4) == 0) {
            HlLock lk;
            had = hlFrGet(from, vf);
        }
        if (had > 0) *zt = vt - had;
        return;
    }
    if (!hlIsWork(from)) return;
    HlLock lk;
    const float had = memcmp(&vt, &vf, 4) == 0 ? hlFrGet(from, vf) : 0.f;
    if (had > 0)
        hlFrSet(to, vt, had);  // a copy of a frame that is lifted already
    else if (lift >= 0.002f && lift <= 0.5f && std::isfinite(vt)) {
        *zt = vt + lift;
        hlFrSet(to, vt + lift, lift);
    } else
        hlFrSet(to, vt, 0);
}
void hipPose(uintptr_t skel) {
    const float off = g_hlOff.load(std::memory_order_relaxed);
    const int slot = g_hlSlot.load(std::memory_order_relaxed);
    if (off == 0 || slot < 0 || skel != g_hlSkel.load(std::memory_order_acquire)) return;
    float liftOut = 0;
    struct Out { float& v; ~Out() { g_hlNow.store(v, std::memory_order_relaxed); } } out{liftOut};  // the copies of the next pass get this pass's lift
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    if (!buf || slot >= n) return;
    for (auto& lg : g_hlLeg)
        for (int sl : lg)
            if (sl < 0 || sl >= n) return;
    const auto L = [&](int sl) { return reinterpret_cast<float*>(buf + size_t(sl) * 48); };
    const auto G = [&](int sl) { return reinterpret_cast<float*>(buf + size_t(n + 1 + sl) * 48); };
    const auto upd = reinterpret_cast<UpdateFn>(g_base + kSkelUpdate);
    float* d = L(slot);
    uintptr_t frame = 0, fmap = 0;
    float* fz = nullptr;
    float pre = 0;
    if (hlJobFrame(skel, frame, fmap)) fz = hlFrameZ(frame, fmap, 0);
    if (fz) {
        hlNoteWork(frame);
        const float v = *fz;
        {
            HlLock lk;
            pre = hlFrGet(frame, v);
        }
        if (!(pre > 0 && std::fabs(d[6] - v) < 1e-4f)) pre = 0;
    } else if (g_hlSeen && d[4] == g_hlLast[0] && d[5] == g_hlLast[1] && d[6] == g_hlLast[2]) {
        liftOut = g_hlNow.load(std::memory_order_relaxed);
        return;  // still our own pose: the game hasn't written a new one
    }
    if (pre > 0) {  // posed from a frame we lifted already: out first
        d[6] -= pre;
        upd(skel);
    }
    const float base[3] = {d[4], d[5], d[6]};
    // before: where the feet are (they stay there), and how high the hips stand over the lower foot
    float F[2][3], Qf[2][4], T0[2][3];
    for (int k = 0; k < 2; ++k) {
        memcpy(F[k], G(g_hlLeg[k][2]) + 4, 12);
        memcpy(Qf[k], G(g_hlLeg[k][2]), 16);
        memcpy(T0[k], G(g_hlLeg[k][0]) + 4, 12);
    }
    const float hip = std::min(T0[0][2], T0[1][2]) - std::min(F[0][2], F[1][2]);
    // only a body standing on its legs is lifted (seated, in a car, lying or swimming the hips are where they belong),
    // and never further than both legs reach
    float cap = 1e9f, legs = 0;
    for (int k = 0; k < 2; ++k) {
        const float* K = G(g_hlLeg[k][1]) + 4;
        const float a[3] = {K[0] - T0[k][0], K[1] - T0[k][1], K[2] - T0[k][2]}, b[3] = {F[k][0] - K[0], F[k][1] - K[1], F[k][2] - K[2]};
        const float reach = (vlen(a) + vlen(b)) * 0.995f;
        const float dx = F[k][0] - T0[k][0], dy = F[k][1] - T0[k][1], dz = T0[k][2] - F[k][2];
        const float room = reach * reach - dx * dx - dy * dy;
        cap = std::min(cap, room > 0 ? std::sqrt(room) - dz : 0.f);
        legs = std::max(legs, reach);
    }
    if (!(legs > 0.05f)) return;
    const float up = std::min(1.f, std::max(0.f, (hip * (1.f + off) / legs - 0.62f) / 0.14f));  // 0 seated .. 1 standing
    float lift = std::min(off * hip * up * up * (3 - 2 * up), cap);
    const float prev = g_hlNow.load(std::memory_order_relaxed);
    if (std::isfinite(lift)) lift = prev + std::min(kHlRate, std::max(-kHlRate, lift - prev));  // no judder within a stride
    if (!std::isfinite(lift) || lift < 0.002f || lift > 0.5f) {
        g_hlSeen = false;
        return;
    }
    d[6] = base[2] + lift;
    if (fz && std::fabs(*fz - (base[2] + pre)) < 1e-4f) {
        *fz = d[6];
        HlLock lk;
        hlFrSet(frame, d[6], lift);
    }
    liftOut = lift;
    g_hlLast[0] = d[4], g_hlLast[1] = d[5], g_hlLast[2] = d[6];
    g_hlSeen = true;
    upd(skel);
    // the legs: two-bone reach back to where each foot was
    for (int k = 0; k < 2; ++k) {
        const int st = g_hlLeg[k][0], sc = g_hlLeg[k][1], sf = g_hlLeg[k][2];
        float T[3], K[3], E[3], Qt[4], Qc[4];
        memcpy(T, G(st) + 4, 12), memcpy(K, G(sc) + 4, 12), memcpy(E, G(sf) + 4, 12);
        memcpy(Qt, G(st), 16), memcpy(Qc, G(sc), 16);
        const float a[3] = {K[0] - T[0], K[1] - T[1], K[2] - T[2]}, b[3] = {E[0] - K[0], E[1] - K[1], E[2] - K[2]};
        const float tf[3] = {F[k][0] - T[0], F[k][1] - T[1], F[k][2] - T[2]};
        const float l1 = vlen(a), l2 = vlen(b);
        float dist = vlen(tf);
        if (l1 < 1e-3f || l2 < 1e-3f || dist < 1e-3f) continue;
        const float reach = (l1 + l2) * 0.998f;
        const float dir[3] = {tf[0] / dist, tf[1] / dist, tf[2] / dist};
        if (dist > reach) dist = reach;
        const float ad = a[0] * dir[0] + a[1] * dir[1] + a[2] * dir[2];
        float pole[3] = {a[0] - dir[0] * ad, a[1] - dir[1] * ad, a[2] - dir[2] * ad};  // the knee stays on its side
        float pl = vlen(pole);
        if (pl < 1e-4f) {
            const float bd = b[0] * dir[0] + b[1] * dir[1] + b[2] * dir[2];
            pole[0] = -(b[0] - dir[0] * bd), pole[1] = -(b[1] - dir[1] * bd), pole[2] = -(b[2] - dir[2] * bd);
            pl = vlen(pole);
            if (pl < 1e-5f) continue;
        }
        const float x = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
        const float y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
        const float nk[3] = {dir[0] * x + pole[0] / pl * y, dir[1] * x + pole[1] / pl * y, dir[2] * x + pole[2] / pl * y};
        const float nf[3] = {dir[0] * dist - nk[0], dir[1] * dist - nk[1], dir[2] * dist - nk[2]};
        float r1[4], r2[4], b1[3], nQt[4], nQc[4], t[4];
        arc(a, nk, r1);
        qrot(r1, b, b1);
        arc(b1, nf, r2);
        qmul(r1, Qt, nQt);
        qmul(r1, Qc, t);
        qmul(r2, t, nQc);
        float* lt = L(st);
        float* lc = L(sc);
        float* lf = L(sf);
        float qp[4], inv[4], o[4];
        const float ltc[4] = {-lt[0], -lt[1], -lt[2], lt[3]};
        qmul(Qt, ltc, qp);  // the thigh's parent, in object space
        inv[0] = -qp[0], inv[1] = -qp[1], inv[2] = -qp[2], inv[3] = qp[3];
        qmul(inv, nQt, o);
        if (!std::isfinite(o[0] + o[1] + o[2] + o[3])) continue;
        float oc[4], of[4];
        inv[0] = -nQt[0], inv[1] = -nQt[1], inv[2] = -nQt[2], inv[3] = nQt[3];
        qmul(inv, nQc, oc);
        inv[0] = -nQc[0], inv[1] = -nQc[1], inv[2] = -nQc[2], inv[3] = nQc[3];
        qmul(inv, Qf[k], of);
        if (!std::isfinite(oc[0] + oc[1] + oc[2] + oc[3] + of[0] + of[1] + of[2] + of[3])) continue;
        memcpy(lt, o, 16), memcpy(lc, oc, 16), memcpy(lf, of, 16);
    }
    upd(skel);
}
// "" or why not.
std::string hipBind(uintptr_t ped, float off) {
    if (off == 0) {
        g_hlOff.store(0);
        return "";
    }
    Skel s;
    if (!openSkel(ped, s)) return "no skeleton";
    const int slot = slotOf(s, boneIndex(s.obj, "skel_root"));
    const char* names[2][3] = {{"skel_l_thigh", "skel_l_calf", "skel_l_foot"}, {"skel_r_thigh", "skel_r_calf", "skel_r_foot"}};
    int leg[2][3];
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 3; ++j)
            if ((leg[k][j] = slotOf(s, boneIndex(s.obj, names[k][j]))) < 0) return std::string("no bone ") + names[k][j];
    if (slot < 0) return "no root bone";
    if (g_hlSkel.load() != s.obj || g_hlSlot.load() != slot) {
        g_hlOff.store(0);
        g_hlSkel.store(0);
        g_hlOwner.store(0);
        g_hlState.store(0);
        g_hlWorkN.store(0);
        g_hlSeen = false;
        memcpy(g_hlLeg, leg, sizeof leg);
        g_hlSlot.store(slot);
        g_hlSkel.store(s.obj, std::memory_order_release);
    }
    g_hlOff.store(std::min(0.45f, std::max(0.f, off)));
    return "";
}

// ---- the callbacks the stubs call --------------------------------------------------------------
std::atomic<int> g_poseFault{0};  // 1: a fault inside the pose callback switched the pose features off
void poseCallback(uintptr_t skel) {
    __try {
        hipPose(skel);
        facePose(skel);
        bouncePose(skel);
        fitPose(skel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_face.live.store(nullptr);
        g_bounce.live.store(nullptr);
        g_fit.live.store(nullptr);
        g_hlOff.store(0);
        g_poseFault.store(1);
    }
}
void copyJobCallback(uintptr_t job) {
    __try {
        hlCopyJob(job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_hlOff.store(0);
        g_poseFault.store(1);
    }
}
void poseJobCallback(uintptr_t job) {
    __try {
        hlPoseJob(job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_hlOff.store(0);
        g_poseFault.store(1);
    }
}
#endif  // _WIN32 && _MSC_VER

// ============================================================================================
//  Applying: UI fiber, every frame
// ============================================================================================
uintptr_t g_ped = 0;            // the ped the values were last written to
int g_pedWho = -1;
std::map<uint32_t, float> g_written;  // body controls we wrote, and what
std::map<uint32_t, std::pair<int, double>> g_fights;
std::set<uint32_t> g_letGo;
bool g_sizeWritten = false;
bool g_poseOk = false;          // the pose hook is in place and the callbacks attached
int g_poseTries = 0;
double g_poseRetryAt = 0;
bool g_hipJobs = false;         // the two job hooks for standing height
double g_nextBind = 0;
uintptr_t g_boundSkel = 0;
int g_boundSlots = 0;
bool g_said = false;
bool g_baseRead = false;        // this character's own body was read on this ped

// The values each control should have for this character: base + the slider (more / less), clamped.
void wanted(const Shape& sh, const std::vector<std::pair<uint32_t, bool>>& present, std::map<uint32_t, float>& out) {
    out.clear();
    auto has = [&](uint32_t id) {
        for (auto& p : present) if (p.first == id) return true;
        return false;
    };
    auto baseOf = [&](uint32_t id) { auto it = sh.base.find(id); return it != sh.base.end() ? it->second : 0.f; };
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (!has(c.more) || sh.body[i] == 0) continue;
        const float s = sh.body[i] / 100.f;
        const bool pair = c.less && has(c.less);
        out[c.more] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.more) + (pair ? std::max(s, 0.f) : s)));
        if (pair) out[c.less] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.less) + std::max(-s, 0.f)));
    }
}

#if defined(_WIN32) && defined(_MSC_VER)
std::vector<Dof> g_dofs;
uint64_t pedObject() { return metaped::pedObject(game::me()); }

// The character played now (JASON, LUCIA), or -1 for anyone else (a model from Peds, no ped).
// Which story character a ped is. VI_GET_PERSCHAR_CHARACTER_HASH answers 0 for the live ped in most of the game (it
// wants the persistent record), so, as game.cpp does, Jason's and Lucia's records are also asked which ped is theirs.
int whoOf(const Ped& p) {
    const uint32_t ch = uint32_t(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(p));
    if (ch == kJasonHash) return JASON;
    if (ch == kLuciaHash) return LUCIA;
    for (int w : {JASON, LUCIA}) {
        const Entity pc = PERSCHAR::_CREATE_PERSISTENT_CHARACTER(w == JASON ? kJasonHash : kLuciaHash);
        if (pc.valid() && PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc) == p) return w;
    }
    return -1;
}
// The answer is kept for the same ped (a switch between Jason and Lucia is another ped) and asked again every 2 s.
Ped g_whoPed;
int g_whoCached = -1;
uint64_t g_whoAt = 0;
int playedWho() {
    if (game::transformed()) return -1;
    const Ped me = game::me();
    if (!game::exists(me)) return -1;
    const uint64_t t = GetTickCount64();
    if (me == g_whoPed && t - g_whoAt < 2000) return g_whoCached;
    const int who = whoOf(me);
    if (who != g_whoCached || me != g_whoPed)
        util::log("bodyshape: the ped played is %s", who == JASON ? "Jason" : who == LUCIA ? "Lucia" : "not Jason or Lucia");
    g_whoPed = me, g_whoCached = who, g_whoAt = t;
    return who;
}

bool ours(uint32_t id) {
    for (const Control& c : kControls)
        if (c.more == id || (c.less && c.less == id)) return true;
    return false;
}
void readBase(uintptr_t store, Shape& sh, int who) {
    dofsOf(store, g_dofs);
    int added = 0;
    for (const Dof& d : g_dofs)
        if (d.has && ours(d.id) && !sh.base.count(d.id)) {
            sh.base[d.id] = std::min(kCtlMax, std::max(kCtlMin, d.value));
            ++added;
        }
    if (added) {
        util::log("bodyshape: %s's own body read: %d control values kept as the base", whoName(who), added);
        touch();
    }
}

// Every frame while there's something to hold: the body controls, put back when the game resets them.
void applyBody(uintptr_t ped, const Shape& sh, double now) {
    const uintptr_t store = storeOf(ped);
    if (!store) return;
    dofsOf(store, g_dofs);
    std::vector<std::pair<uint32_t, bool>> present;
    present.reserve(g_dofs.size());
    for (const Dof& d : g_dofs) present.emplace_back(d.id, d.has);
    std::map<uint32_t, float> want;
    wanted(sh, present, want);
    // a control we wrote that is back at its start: the character's own value goes back once, then it's the game's
    for (auto it = g_written.begin(); it != g_written.end();) {
        if (want.count(it->first)) { ++it; continue; }
        auto b = sh.base.find(it->first);
        if (b != sh.base.end()) guardedSet(store, it->first, b->second);
        it = g_written.erase(it);
    }
    for (const auto& w : want) {
        if (g_letGo.count(w.first)) continue;
        const Dof* d = nullptr;
        for (const Dof& x : g_dofs) if (x.id == w.first) { d = &x; break; }
        if (!d) continue;
        if (d->has && std::fabs(d->value - w.second) <= 1e-4f) continue;
        // a control the game sets back again and again is one its animation drives: holding it makes the body twitch
        auto& f = g_fights[w.first];
        if (now - f.second > 3.0) f = {0, now};
        if (++f.first > 45) {
            g_letGo.insert(w.first);
            util::log("bodyshape: the game keeps setting control %08X back (%d times in %.1f s): left to the game", w.first, f.first, now - f.second);
            continue;
        }
        if (guardedSet(store, w.first, w.second)) g_written[w.first] = w.second;
    }
}

// The pose features (face, bounce, fit, standing): bound again when a value changed, and once a second if the
// skeleton changed (a load, a model change, other clothes).
void applyPose(uintptr_t ped, const Shape& sh, double now, bool changed) {
    const float own = sh.own > 0 ? sh.own : 1.f;
    const float onPed = sizeNow(ped);
    const float hipShare = sh.stand && onPed > 0 ? std::max(0.f, onPed / own - 1.f) : 0.f;
    const bool need = anyFace(sh) || anyBounce(sh) || anyFit(sh) || hipShare >= 0.01f;
    if (!need) {
        if (g_face.live.load() || g_bounce.live.load() || g_fit.live.load() || g_hlOff.load() != 0) {
            g_face.live.store(nullptr);
            g_bounce.live.store(nullptr);
            g_fit.live.store(nullptr);
            g_hlOff.store(0);
        }
        return;
    }
    if (!g_poseWhy.empty() || g_poseFault.load()) return;
    if (!g_poseOk) {
        // a game thread can be inside the routine's first bytes at that moment: tried again a few times, 5 s apart
        if (now < g_poseRetryAt) return;
        const std::string why = installHook(H_POSE);
        if (!why.empty()) {
            if (++g_poseTries < 4 && why.find("stayed inside") != std::string::npos) {
                g_poseRetryAt = now + 5.0;
                util::log("bodyshape: pose hook not in place yet (%s): trying again in 5 s", why.c_str());
                return;
            }
            g_poseWhy = why;
            util::log("bodyshape: face, fit, bounce and standing can't run: %s", why.c_str());
            util::toast("Body Shape: face, fit and bounce aren't available: %s", i18n::tr(why).c_str());
            return;
        }
        attach(H_POSE, &poseCallback);
        g_poseOk = true;
    }
    if (hipShare >= 0.01f && !g_hipJobs) {
        g_hipJobs = true;  // tried once
        std::string why = installHook(H_COPY);
        if (why.empty()) why = installHook(H_POSEJOB);
        if (why.empty()) {
            attach(H_COPY, &copyJobCallback);
            attach(H_POSEJOB, &poseJobCallback);
        } else
            util::log("bodyshape: standing height: hair and lashes may not follow a taller body: %s", why.c_str());
    }
    bool again = changed;
    if (now >= g_nextBind) {
        g_nextBind = now + 1.0;
        Skel s;
        if (openSkel(ped, s) && (s.obj != g_boundSkel || s.n != g_boundSlots)) {
            g_boundSkel = s.obj, g_boundSlots = s.n;
            again = true;
        }
        if (std::fabs(g_hlOff.load() - std::min(0.45f, hipShare)) > 0.002f) again = true;
    }
    if (!again) return;
    // a drag moves a slider every frame: bind at most every 100 ms (the ring's set a pose thread still reads is safe)
    static double lastBind = -1;
    if (now - lastBind < 0.1) { g_bodyDirty = true; return; }
    lastBind = now;
    const bool face = faceBind(ped, sh), bounce = bounceBind(ped, sh), fit = fitBind(ped, sh);  // all three, whatever one says
    const bool ok = face && bounce && fit;
    hipBind(ped, hipShare >= 0.01f ? hipShare : 0.f);
    if (!ok && !g_said) {
        g_said = true;
        util::log("bodyshape: this body has no skeleton to shape yet (loading?): tried again in a second");
    }
}
#endif

}  // namespace

// ============================================================================================
//  Public
// ============================================================================================
bool supported(std::string* why) {
#if defined(_WIN32) && defined(_MSC_VER)
    const bool ok = check();
    if (!ok && why) *why = g_why;
    return ok;
#else
    if (g_simOn) return true;
    if (why) *why = "needs game build 1.0.2.1";
    return false;
#endif
}
void simSet(bool on, int who) {
    g_simOn = on;
    g_simWho = who == JASON ? JASON : LUCIA;
}

void tick(double now) {
    load();
    if (g_dirtySave && now >= g_saveAt) {
        g_dirtySave = false;
        save();
    }
#if defined(_WIN32) && defined(_MSC_VER)
    if (!check()) return;
    if (g_coreFault.load()) {
        static bool told = false;
        if (!told) {
            told = true;
            util::log("bodyshape: a game call faulted: Body Shape is off until you restart");
            util::toast("Body Shape: a game call failed; it's off until you restart (ViceHook.log)");
        }
        return;
    }
    if (g_poseFault.load() == 1) {
        g_poseFault.store(2);
        util::log("bodyshape: a fault inside the game's pose: face, fit, bounce and standing are off until you restart");
        util::toast("Body Shape: face, fit and bounce switched off after a fault (ViceHook.log)");
    }
    // Nothing set for either character and nothing of ours on the game: nothing to do (not even asking who is played).
    if (!anyActive(g_s[0]) && !anyActive(g_s[1]) && g_written.empty() && !g_sizeWritten && !g_face.live.load() && !g_bounce.live.load() &&
        !g_fit.live.load() && g_hlOff.load() == 0)
        return;
    const int who = playedWho();
    const int was = g_who;
    g_who = who;
    if (who != was && g_root >= 0) {
        const int m = ui::currentMenu();
        bool ours = m == g_root || m == g_faceMenu || m == g_fitMenu || m == g_bounceMenu;
        for (int g : g_groupMenu) ours = ours || m == g;
        for (int g : g_faceSect) ours = ours || m == g;
        if (ours) ui::refresh();
    }
    if (who < 0) {  // another model: its skeleton isn't shaped
        if (g_face.live.load() || g_bounce.live.load() || g_fit.live.load()) {
            g_face.live.store(nullptr);
            g_bounce.live.store(nullptr);
            g_fit.live.store(nullptr);
        }
        g_hlOff.store(0);
        return;
    }
    Shape& sh = g_s[who];
    const uintptr_t ped = uintptr_t(pedObject());
    if (!ped) return;
    if (ped != g_ped || who != g_pedWho) {
        // Jason and Lucia can share one ped: what was written for the one played before goes back to that one's own
        if (ped == g_ped && g_pedWho >= 0 && !g_written.empty()) {
            const uintptr_t store = storeOf(ped);
            for (const auto& w : g_written) {
                auto b = g_s[g_pedWho].base.find(w.first);
                if (store && b != g_s[g_pedWho].base.end()) guardedSet(store, w.first, b->second);
            }
        }
        if (ped == g_ped && g_pedWho >= 0 && g_sizeWritten && g_s[g_pedWho].own > 0) sizeSet(ped, g_s[g_pedWho].own - 1.f);
        g_written.clear();
        g_fights.clear();
        g_letGo.clear();
        g_sizeWritten = false;
        g_ped = ped, g_pedWho = who;
        g_boundSkel = 0;
        g_bodyDirty = true;
        g_baseRead = false;
    }
    // the character's own size and body, read the first time something is set, before anything of ours is on them
    // (kept in bodyshape.ini, so later starts and an Insert reload use the same)
    if (sh.own <= 0 && anyActive(sh)) {
        const float s = sizeNow(ped);
        if (s > 0.8f && s < 1.25f) {
            sh.own = s;
            util::log("bodyshape: %s's own size is %.3f", whoName(who), s);
            touch();
        }
    }
    if (!g_baseRead && anyBody(sh)) {
        if (const uintptr_t store = storeOf(ped)) {
            readBase(store, sh, who);
            g_baseRead = true;
        }
    }
    if (g_bodyDirty) {  // a slider moved: controls the game took back are tried again
        g_letGo.clear();
        g_fights.clear();
    }
    if ((anyBody(sh) && g_baseRead) || !g_written.empty()) applyBody(ped, sh, now);
    // size: held every frame (the game puts its own back); back to the character's own once. Not before the
    // character's own size is known (it's the floor).
    const float own = sh.own > 0 ? sh.own : 1.f;
    const float want = std::min(kMaxSize, std::max(own, own * sh.size / 100.f));
    if (sh.own > 0 && want > own + 1e-4f) {
        sizeSet(ped, want - 1.f);
        g_sizeWritten = true;
    } else if (g_sizeWritten) {
        sizeSet(ped, own - 1.f);
        g_sizeWritten = false;
    }
    const bool changed = g_bodyDirty || g_faceDirty || g_fitDirty || g_bounceDirty;
    g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = false;
    applyPose(ped, sh, now, changed);
#else
    (void)now;
#endif
}

void off() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_state > 0 && g_ped && g_pedWho >= 0) {
        if (const uintptr_t store = storeOf(g_ped))
            for (const auto& w : g_written) {
                auto b = g_s[g_pedWho].base.find(w.first);
                if (b != g_s[g_pedWho].base.end()) guardedSet(store, w.first, b->second);
            }
        if (g_sizeWritten && g_s[g_pedWho].own > 0) sizeSet(g_ped, g_s[g_pedWho].own - 1.f);
        util::log("bodyshape: the character's own body put back");
    }
    g_written.clear();
    g_sizeWritten = false;
    g_face.live.store(nullptr);
    g_bounce.live.store(nullptr);
    g_fit.live.store(nullptr);
    g_hlOff.store(0);
    g_ped = 0;
    g_pedWho = -1;
#endif
    if (g_dirtySave) {
        g_dirtySave = false;
        save();
    }
}

void shutdown(bool processExit) {
#if defined(_WIN32) && defined(_MSC_VER)
    // DllMain: no game calls. The stubs stay (they're never freed); only our callbacks go, once no thread is inside
    // them. When the whole game is exiting its other threads are gone already: nothing to wait for.
    g_face.live.store(nullptr);
    g_bounce.live.store(nullptr);
    g_fit.live.store(nullptr);
    g_hlOff.store(0);
    if (g_state > 0) detachAll(!processExit);
#else
    (void)processExit;
#endif
}

// ============================================================================================
//  The menu: Wardrobe > Body Shape
// ============================================================================================
namespace {
void refreshWho() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (check()) g_who = playedWho();
#else
    g_who = g_simOn ? g_simWho : -1;
#endif
}
std::string status() {
    std::string why;
    if (!supported(&why)) return why;
    refreshWho();
    if (g_who < 0) return "Only on Jason or Lucia";
    return whoName(g_who);
}
bool usable(std::string* why) {
    if (!supported(why)) return false;
    refreshWho();
    if (g_who < 0) {
        if (why) *why = "Body Shape works on Jason and Lucia: go back to your story character (Model Changer > Restore Original Character).";
        return false;
    }
    return true;
}
// A page that can't shape anything says why, and nothing else.
bool header(ui::Menu& m) {
    std::string why;
    if (usable(&why)) return true;
    m.info("Not Available", why, [why] { return i18n::tr(why); });
    return false;
}
float avgOf(const Shape& s, int kind) {
    float sum = 0;
    int n = 0;
    for (int i = 0; i < NC; ++i)
        if (kControls[i].kind == kind) sum += s.body[i], ++n;
    return n ? sum / n : 0.f;
}
void setAll(Shape& s, int kind, float v) {
    for (int i = 0; i < NC; ++i)
        if (kControls[i].kind == kind) s.body[i] = v;
}
// The body controls the character's body has (a man's body has no breast controls, say).
std::set<uint32_t> presentControls() {
    std::set<uint32_t> out;
#if defined(_WIN32) && defined(_MSC_VER)
    if (!check() || g_coreFault.load()) return out;
    if (const uintptr_t store = storeOf(uintptr_t(pedObject()))) {
        dofsOf(store, g_dofs);
        for (const Dof& d : g_dofs) out.insert(d.id);
    }
#endif
    return out;
}
float rnd(float lo, float hi) { return lo + (hi - lo) * float(rand() % 10001) / 10000.f; }
float snap(float v, float step) { return std::round(v / step) * step; }

void randomBody(Shape& s) {
    const float fat = rnd(-45.f, 70.f), mus = rnd(-10.f, 60.f);
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (c.kind == 1) s.body[i] = snap(fat + rnd(-15.f, 15.f), 5.f);
        else if (c.kind == 2) s.body[i] = snap(mus + rnd(-12.f, 12.f), 5.f);
        else s.body[i] = snap(c.less ? rnd(-40.f, 45.f) : rnd(-15.f, 50.f), 5.f);
    }
}
void randomFace(Shape& s) {
    for (int i = 0; i < NF; ++i) s.face[i] = kFace[i].random ? snap(rnd(-60.f, 60.f), 5.f) : 0.f;
}

void groupPage(ui::Menu& m, int g) {
    if (!header(m)) return;
    Shape& s = cur();
    const std::set<uint32_t> have = presentControls();  // empty: not known (no game, loading): every row shows
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (c.group != g || (!have.empty() && !have.count(c.more))) continue;
        const bool pair = c.less != 0;
        std::string desc = c.kind == 1 ? "More (right) or less (left) fat here than the character has. Body Fat "
                                         "moves this with the rest."
                         : c.kind == 2 ? "Muscle here: right is more. Body Muscle moves it with the rest."
                         : pair ? "Right is more, left is less than the character's own."
                                : "Right is more than the character's own.";
        m.real(c.label, &s.body[i], pair ? -100.f : -50.f, 150.f, 5.f, "%+.0f%%", desc, [] { g_bodyDirty = true; touch(); }).exp();
    }
    m.action("Reset This Page", "Every slider on this page back to the character's own.", [g] {
        Shape& s = cur();
        for (int i = 0; i < NC; ++i)
            if (kControls[i].group == g) s.body[i] = 0;
        g_bodyDirty = true;
        touch();
        ui::refresh();
    });
}

void facePage(ui::Menu& m, int sect) {
    if (!header(m)) return;
    Shape& s = cur();
    for (int i = 0; i < NF; ++i) {
        if (kFace[i].section != sect) continue;
        m.real(kFace[i].label, &s.face[i], -100.f, 100.f, 5.f, "%+.0f%%", "Right is more, left is less. 0 is the character's own.",
               [] { g_faceDirty = true; touch(); }).exp();
    }
}
}  // namespace

int buildMenu() {
    load();
    const int firstPage = ui::menuCount();  // every page made here keeps its values in bodyshape.ini, not Remember Options
    g_root = ui::create("Body Shape", "body_shape");
    for (int g = 0; g < G_COUNT; ++g) {
        g_groupMenu[g] = ui::create(kGroupName[g]);
        ui::get(g_groupMenu[g]).rebuild = [g](ui::Menu& m) { groupPage(m, g); };
    }
    g_faceMenu = ui::create("Face Shape");
    for (int f = 0; f < S_COUNT; ++f) {
        g_faceSect[f] = ui::create(kFaceSection[f]);
        ui::get(g_faceSect[f]).rebuild = [f](ui::Menu& m) { facePage(m, f); };
    }
    ui::get(g_faceMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        static const char* const desc[S_COUNT] = {"Head width, height and depth, the back of the head.", "Jaw and chin: size, width, forward, height.",
                                                  "Cheek fullness, out, height.", "Eye size, spacing, height and depth; iris and pupil size.",
                                                  "Ear size, out, height; earlobes, ear tips.", "Teeth size, throat, neck sides."};
        for (int f = 0; f < S_COUNT; ++f) m.link(kFaceSection[f], g_faceSect[f], desc[f]);
        m.action("Random Face", "A random face shape (again for another one).", [] { randomFace(cur()); g_faceDirty = true; touch(); ui::refresh(); }).exp();
        m.action("Reset Face", "Every face slider back to the character's own.", [] {
            for (float& v : cur().face) v = 0;
            g_faceDirty = true;
            touch();
            ui::refresh();
        });
    };
    g_fitMenu = ui::create("Clothes Fit");
    ui::get(g_fitMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        for (int i = 0; i < NFIT; ++i)
            m.real(kFit[i].label, &s.fit[i], kFit[i].lo, kFitHi, 0.5f, "%+.1f cm", kFit[i].desc, [] { g_fitDirty = true; touch(); }).exp();
        m.action("Reset Clothes Fit", "Everything back to the game's own fit.", [] {
            for (float& v : cur().fit) v = 0;
            g_fitDirty = true;
            touch();
            ui::refresh();
        });
    };
    g_bounceMenu = ui::create("Bounce");
    ui::get(g_bounceMenu).rebuild = [](ui::Menu& m) {
        if (!header(m)) return;
        Shape& s = cur();
        for (int i = 0; i < 4; ++i)
            m.real(kBounce[i].label, &s.bounce[i], 0.f, kBounce[i].hi, i < 2 ? 10.f : 5.f, "%.0f%%", kBounce[i].desc, [] { g_bounceDirty = true; touch(); }).exp();
        m.action("Bounce Off", "Back to the game's own motion.", [] {
            Shape& s = cur();
            for (int i = 0; i < 4; ++i) s.bounce[i] = kBounce[i].def;
            g_bounceDirty = true;
            touch();
            ui::refresh();
        });
    };
    ui::get(g_root).rebuild = [](ui::Menu& m) {
        m.info("Character", "Body Shape works on the story character you play. Jason and Lucia keep separate "
                            "settings, put back every time you play them.", [] { return i18n::tr(status()); });
        if (!header(m)) return;
        Shape& s = cur();
        g_macro[0] = avgOf(s, 1);
        g_macro[1] = avgOf(s, 2);
        m.real("Body Fat", &g_macro[0], -100.f, 120.f, 5.f, "%+.0f%%", "More (right) or less (left) fat everywhere "
                                                                       "at once. The pages below fine-tune each "
                                                                       "part.",
               [] { setAll(cur(), 1, g_macro[0]); g_bodyDirty = true; touch(); }).exp();
        m.real("Body Muscle", &g_macro[1], -40.f, 120.f, 5.f, "%+.0f%%", "Muscle on every body part at once. The pages below fine-tune each part.",
               [] { setAll(cur(), 2, g_macro[1]); g_bodyDirty = true; touch(); }).exp();
        const float own = s.own > 0 ? s.own : 1.f;
        const float maxPct = std::floor(kMaxSize / own * 100.f);
        m.real("Body Size", &s.size, 100.f, maxPct, 1.f, "%.0f%%", "The whole body bigger, as a share of the "
                                                                   "character's own size (100%). It never goes "
                                                                   "smaller.",
               [] { g_bodyDirty = true; touch(); }).exp();
        m.toggle("Stand Straight When Taller", &s.stand, "A taller body stands on bent knees in this game. This "
                 "raises the hips and straightens the legs so the feet stay on the ground.", [] { g_bodyDirty = true; touch(); }).exp();
        for (int g = 0; g < G_COUNT; ++g) m.link(kGroupName[g], g_groupMenu[g], kGroupDesc[g]);
        m.link("Face Shape", g_faceMenu, "Head, jaw, chin, cheeks, eyes, ears, teeth and neck.");
        m.link("Clothes Fit", g_fitMenu, "Clothes further from the body or closer, in centimetres; shoulder width and arm length.");
        m.link("Bounce", g_bounceMenu, "Breast and butt bounce, softness and settling.");
        m.action("Random Body", "A random body: fat, muscle and shape (again for another one).", [] {
            randomBody(cur());
            g_bodyDirty = true;
            touch();
            ui::refresh();
        }).exp();
        m.action("Reset Body", "Every body slider and the size back to the character's own (face, fit and bounce stay).", [] {
            Shape& s = cur();
            for (float& v : s.body) v = 0;
            s.size = 100.f;
            g_bodyDirty = true;
            touch();
            ui::refresh();
        });
        m.action("Reset Everything", "Body, size, face, clothes fit and bounce all back to the character's own.", [] {
            Shape& s = cur();
            const auto base = s.base;
            const float own = s.own;
            s = Shape{};
            s.base = base, s.own = own;
            g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = true;
            touch();
            ui::refresh();
            util::notify("Body Shape: %s's own body is back", i18n::tr(whoName(g_who)).c_str());
        });
    };
    for (int id = firstPage; id < ui::menuCount(); ++id) ui::get(id).remember = false;
    return g_root;
}

void resetAll() {
    for (Shape& s : g_s) {
        const auto base = s.base;
        const float own = s.own;
        s = Shape{};
        s.base = base, s.own = own;
    }
    g_bodyDirty = g_faceDirty = g_fitDirty = g_bounceDirty = true;
    g_dirtySave = true;
    g_saveAt = util::now();
}

}  // namespace bodyshape
