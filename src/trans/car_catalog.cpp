#include "trans/car_catalog.hpp"

#include <algorithm>
#include <iterator>

namespace trans {
namespace {

// Names and hashes from VISE's vehicle catalogue (MIT) for Scarlett 1.0.2.1, see tools/drive/cars.txt. Models whose real counterpart is not
// clear are left out: their numbers decide.
constexpr CarEntry kCars[]{
    {0x006FB8715D528CAE, Kind::ModernMuscle, 0, 5500}, // '19 Bravado Buffalo
    {0x01A1AE9AB2380F78, Kind::ModernMuscle, 0, 6000}, // Vapid Dominator
    {0x047F7E807B407545, Kind::DirtBike, 0}, // Mer-Can Outlaw
    {0x0664E3ECEF2012C2, Kind::Cruiser, 0}, // '72 Western Cliffhanger
    {0x071F190F26C024CC, Kind::OldSedan, 0}, // '83 Willard Moocher
    {0x074C429DDE950BC5, Kind::Superbike, 0}, // Nagasaki SFB 1000
    {0x08B52B6B0C6D8F2C, Kind::Sports, 0, 6500}, // Dinka Chavos XS
    {0x090032E09079F6FE, Kind::Luxury, 0, 6500}, // Bravado Bison 1800
    {0x096412BE222F408B, Kind::Economy, 0, 6000}, // '98 Karin Feroci
    {0x0969E976D376E60B, Kind::Luxury, 0, 6500}, // Dundreary Landstalker XL
    {0x0BC314DB3E5FF14F, Kind::Luxury, 0, 7500}, // Vapid Sandking XT
    {0x0BF60E4074345147, Kind::OldMuscle, 0, 6200}, // '72 Declasse Picador
    {0x1064EA864C37F874, Kind::OldPickup, 0, 5000}, // Bravado Swamp Blaster
    {0x109C27150483CB0F, Kind::Luxury, 0, 5500}, // Bravado Dorado
    {0x10B562DEC1E138AA, Kind::OldMuscle, 0, 7000}, // '67 Dominator Buggy
    {0x10D323D555AC74DB, Kind::DirtBike, 0}, // Maibatsu Sanchez
    {0x1226EFAFEE3CCE80, Kind::Luxury, 0}, // Declasse Granger
    {0x1798B68C10F9C5D6, Kind::Luxury, 0, 5000}, // Vapid Riata
    {0x17CBD2686317A450, Kind::OldPickup, 0, 5500}, // Brute Taco Van
    {0x17E47FD641C94862, Kind::Sports, 0}, // Emperor Sultan
    {0x1A57DBC37E9F7092, Kind::Economy, 0, 6500}, // BF Greta
    {0x1E4C5B339626C217, Kind::ModernMuscle, 0, 7500}, // Bravado Gauntlet Hellfire
    {0x218ED6596DF2B209, Kind::OldPickup, 0, 6500}, // Vapid Marshall
    {0x21D5061307A28EDC, Kind::OldPickup, 0, 5500}, // '78 Osprey Journey
    {0x233129AD7F008CCF, Kind::Luxury, 0, 6500}, // Pfister Astron
    {0x2334AD44ED971FF4, Kind::Luxury, 0, 8000}, // Benefactor Schutzen
    {0x23C17EE8ED35894A, Kind::Sports, 0, 6500}, // Obey 8F Drafter
    {0x2559BA9E0E35B891, Kind::OldSedan, 0}, // '95 Willard Trotter
    {0x263BED25BE0A4AFA, Kind::OldSedan, 0}, // '80 Declasse Impaler
    {0x272CFEA2B47C0A26, Kind::OldPickup, 0}, // '70 Vapid Reclaimer
    {0x2C2AED8CDC208C27, Kind::LightClassic, 0, 5500}, // '85 Dinka Blista
    {0x2C53994D504CB073, Kind::Luxury, 0, 6500}, // Vapid Reclaimer
    {0x2E0B7176D1978A5C, Kind::Luxury, 0, 6500}, // Benefactor Dubsta
    {0x2E5F37F8732E594F, Kind::Truck, 0}, // Maibatsu Mule
    {0x2F81C06CC0A606B0, Kind::OldMuscle, 3}, // '32 Vapid Hustler
    {0x30034415462A23E1, Kind::ModernMuscle, 0, 6500}, // Declasse Vigero ZX Convertible
    {0x303FCE14BF767611, Kind::Superbike, 0}, // Principe Alvino V1
    {0x321B763D05866BAD, Kind::Sports, 0, 6500}, // Ubermacht Cypher
    {0x334A71C4C0F2E29E, Kind::Economy, 0, 6000}, // Albany Primo
    {0x370BE17E0B6B7ED5, Kind::Sports, 0, 6500}, // Dinka Sugoi
    {0x37BBC46694970469, Kind::OldPickup, 0, 6000}, // HVY Wastelander
    {0x3907B800D6180FB1, Kind::Luxury, 0}, // Schyster PMP 700
    {0x3A3B70BC9FAEDEE9, Kind::OldPickup, 0, 6200}, // '67 Declasse Yosemite
    {0x3D45E1E69EC09232, Kind::OldMuscle, 0, 6200}, // '72 Declasse Tulip
    {0x3E06C57806FDECD2, Kind::Economy, 0, 5000}, // Karin Asterope GZ
    {0x3E6C5CF47EB6609D, Kind::Superbike, 0}, // Principe Lectro
    {0x3FF96578A9E94CCE, Kind::OldSedan, 0}, // '77 Albany Manana
    {0x40992EE4E6B8203D, Kind::Luxury, 0, 6500}, // Gallivanter Baller ST-D
    {0x42DC813EB4C33611, Kind::Luxury, 0, 7000}, // Canis Kamacho
    {0x4491DD0C59FF2889, Kind::Sixties, 0}, // '61 Sirius Sungrazer
    {0x449A8943A9DA8B26, Kind::Truck, 0}, // JoBuilt MB2-10
    {0x45F41128D3E3CCE2, Kind::Sports, 0, 6000}, // Pfister Growler
    {0x460AE9E4BC7992D1, Kind::Sports, 0, 7500}, // Ubermacht APOC
    {0x4892BE1F9E76DE37, Kind::Sports, 0, 6000}, // Bravado Banshee
    {0x48AE8B3AD2BCF538, Kind::OldMuscle, 0, 5500}, // '68 Classique Stallion
    {0x4956E53AFB9AE09A, Kind::LightClassic, 0, 5000}, // '85 Ubermacht Sentinel
    {0x4A107770FE63D53A, Kind::ModernMuscle, 0, 7500}, // '07 Bravado Buffalo
    {0x4B82320CC5293143, Kind::DirtBike, 0}, // Dinka Verus
    {0x4BAA0F622BBAB2AD, Kind::Luxury, 0, 5000}, // Benefactor XLS
    {0x4C4015FEB328AF2C, Kind::LightClassic, 0, 5500}, // '85 Karin Futo
    {0x4D2A4F546914F0A4, Kind::OldMuscle, 0, 7000}, // '74 Declasse Vamos
    {0x4D7D198C1208432D, Kind::LightClassic, 0, 7000}, // Reynolds Kit Car
    {0x4F973E5E23201EB3, Kind::OldPickup, 0, 5500}, // '92 Mammoth Patriot
    {0x5003005B5D442414, Kind::OldPickup, 0, 7500}, // '84 Declasse Bobcat XL
    {0x502184DCCEADEC47, Kind::DirtBike, 0}, // Maibatsu Manchez
    {0x503D4B6178ED53FF, Kind::Sports, 0, 7500}, // Benefactor Schafter V12
    {0x53A3F4AE497E0C3B, Kind::Supercar, 0, 10000}, // Piccia Furia
    {0x5414B212485DF7C9, Kind::Luxury, 0, 7500}, // Vapid Sandking XL
    {0x541613F9417C82BA, Kind::Supercar, 5, 6000}, // '96 Pegassi Infernus
    {0x5C47104599AA0B25, Kind::OldMuscle, 0}, // '65 Vapid Dominator
    {0x5CC62112F58B4E42, Kind::Supercar, 0}, // Taci Ragno
    {0x5E9E7A5F19DC7A1A, Kind::OldMuscle, 0}, // '65 Albany Buccaneer
    {0x6034E585C058FD02, Kind::OldPickup, 5, 5500}, // '95 Bravado Bison
    {0x606B327520962239, Kind::OldMuscle, 0, 5500}, // '78 Declasse Tulip M-100
    {0x64C00B97DCD65192, Kind::Economy, 0}, // Bravado Aphid
    {0x65A46D35B8A9CFAD, Kind::OldPickup, 0}, // '70 Vapid Ganado
    {0x6B51DDE796318472, Kind::OldSedan, 0}, // '65 Dundreary Chino
    {0x6CA96923A869BA29, Kind::OldSedan, 0, 5500}, // '93 Dundreary Arcturus
    {0x6D2E53BDC0867BE1, Kind::OldPickup, 0, 5500}, // '98 Declasse Burrito
    {0x72373068D9E0599E, Kind::OldSedan, 0, 5500}, // '98 Vapid Stanier
    {0x72439F02BA1A9AC3, Kind::Sixties, 0, 7000}, // '67 Transgressor
    {0x72D7BF7ED381CA0C, Kind::ModernMuscle, 0, 6500}, // Vapid Dominator GT
    {0x72FF33CB56CBAFCB, Kind::Luxury, 0, 6500}, // Vapid Caracara 4x4
    {0x736D06980A834213, Kind::Superbike, 0}, // Nagasaki Carbon RS
    {0x78BDE0055076A5DE, Kind::OldSedan, 0}, // '85 Schyster Woodland
    {0x7BC49229355A3150, Kind::Sixties, 0, 7000}, // '64 Declasse Mamba GT
    {0x7D409A35DAD5745B, Kind::OldMuscle, 0}, // '77 Imponte Phoenix
    {0x81BDC927EE9C8D03, Kind::Luxury, 0, 7500}, // Bravado Bison
    {0x81C17FD1616D25F4, Kind::Sports, 0, 5000}, // Declasse Akane
    {0x82626DC593D0A997, Kind::DirtBike, 0}, // DZY 80
    {0x879E06ECBD2569E2, Kind::Luxury, 0, 6500}, // Bravado Gresley XT
    {0x87B6C9B709DD0B2F, Kind::Superbike, 0}, // Principe Esskey
    {0x896C98E9E590C2EB, Kind::Luxury, 0, 5500}, // Declasse Yosemite 1500
    {0x89A0FB6C8537830E, Kind::OldMuscle, 0, 7000}, // '69 Bravado Gauntlet Custom
    {0x8DB3B5E206EACA67, Kind::OldSedan, 0}, // '85 Albany Emperor
    {0x8F3AF4A6D6096AE5, Kind::Luxury, 0, 6500}, // Bravado Bison 3800
    {0x910B1F8191B0BE04, Kind::Sports, 0, 8500}, // Ocelot Jugular
    {0x9132B1FA6B156C7C, Kind::Supercar, 0, 10000}, // Progen Emerus
    {0x94A0AD092C470C9D, Kind::Cruiser, 0}, // LCC Avarus
    {0x9694FFEC76339500, Kind::OldPickup, 0}, // '74 Bravado Youga
    {0x96CED66C211414ED, Kind::Luxury, 0, 6500}, // Vapid Aleutian
    {0x96E180FBD7265F71, Kind::OldPickup, 0, 5500}, // '79 Bravado Youga XL
    {0x96F79E5E3405B7E9, Kind::Sports, 0, 7000}, // Invetero Coquette D10
    {0x973E6181F0D879DD, Kind::Sports, 0, 5500}, // Obey Tailgater S
    {0x98616824B640027A, Kind::Supercar, 0, 7000}, // Truffade Thrax
    {0x98DF87F7F6F8963D, Kind::Luxury, 0, 6500}, // Ubermacht Rebla GTS
    {0x9E726DFFC8D22DEC, Kind::Cruiser, 0}, // Western Sovereign 107
    {0x9F29DF31FB88898F, Kind::OldPickup, 5, 5500}, // '95 Bravado Bison 900
    {0xA01897A6CC17886A, Kind::Luxury, 0, 7000}, // Pegassi Toros
    {0xA2D98D0BFF75BABB, Kind::Truck, 0}, // Cartright Hauler
    {0xA31EFFE428B7274C, Kind::Cruiser, 0}, // Western Nightblade
    {0xA3BA78A119B73731, Kind::Luxury, 0, 6000}, // Vapid Guardian TX2
    {0xA50F1E0137DD851F, Kind::Luxury, 0, 6000}, // Vapid Montagne XL
    {0xA63BAA8E11CBBCFF, Kind::DirtBike, 0}, // DZY 200
    {0xA6476A758597B199, Kind::OldMuscle, 0, 6200}, // '72 Schyster Deviant
    {0xA7F6AF9F0637077C, Kind::Supercar, 5, 5500}, // '95 Grotti Cheetah
    {0xA8F68CE7E46E0D83, Kind::ModernMuscle, 0, 6000}, // '95 Declasse Impaler SZ
    {0xAB50F48174204E80, Kind::Sports, 0, 6500}, // Grotti Carbonizzare
    {0xAB82B7E169E2278E, Kind::Sports, 5, 6000}, // '97 Maibatsu Penumbra FF
    {0xAB8A9425D879B1C4, Kind::Luxury, 0, 6500}, // Vapid Montagne
    {0xABC6A0AF403D7B74, Kind::Cruiser, 0}, // Western Zombie Bobber
    {0xAC66DA55BED1EB5F, Kind::Luxury, 0, 6500}, // Gallivanter Baller
    {0xAE4C6DB4025AB2FE, Kind::LightClassic, 4, 5000}, // '77 BF Bandito
    {0xAEBBE86DFF3FAC68, Kind::OldPickup, 0, 6200}, // '82 Canis Crawler
    {0xAFB9906D03F76A66, Kind::Economy, 0, 5500}, // Bravado Sojourn
    {0xB0BE6E84D970FC62, Kind::OldSedan, 0}, // '71 Declasse Parkland
    {0xB1AABBE379E6C06B, Kind::Truck, 0}, // '97 Interstate Benson
    {0xB6D4DCD1E5ACCBE0, Kind::Supercar, 0, 10000}, // Pegassi Vitello
    {0xB74B3DC9EF39491E, Kind::OldPickup, 0, 6000}, // '81 Declasse Walton
    {0xB9B9435DF4F32CE5, Kind::OldPickup, 3}, // '55 Declasse Bobcat 500
    {0xBBE573F0B7DA49A8, Kind::Superbike, 0}, // Dinka Double-T
    {0xBCAF15C845737BDD, Kind::Economy, 0}, // Karin Vivanite
    {0xBD6121AD56729DC4, Kind::Truck, 0}, // '99 Interstate Stockade
    {0xBF0A70C52349C98F, Kind::Luxury, 0, 7500}, // Vapid Stanier G2
    {0xBFB1B6CF400D352A, Kind::Luxury, 0, 7500}, // Canis Mesa
    {0xC5101D817A676095, Kind::OldMuscle, 3}, // '56 Vapid Slamvan
    {0xC5DFEB180225A12A, Kind::Supercar, 0, 9000}, // Pegassi Tempesta
    {0xC63881012176A9D4, Kind::DirtBike, 0}, // '72 Dinka Enduro
    {0xC7F646CD87F9A2F4, Kind::Superbike, 0}, // Ubermacht FCR 1000
    {0xC9B18CF6B7CCF553, Kind::ModernMuscle, 0, 6000}, // Vapid Dominator ASP
    {0xCAD62DB35E82D608, Kind::Sports, 0}, // Emperor Vectre
    {0xCECE28CC3ED61D3E, Kind::Sports, 0, 7500}, // Benefactor Spritz
    {0xD13C87879EDBAE35, Kind::LightClassic, 0, 7500}, // '88 Pfister Comet
    {0xD15B07BA93B816BD, Kind::OldSedan, 3}, // '50 Albany Hermes
    {0xD3A19CECE719C563, Kind::Sports, 5, 6000}, // '90 Annis Elegy
    {0xD71B36A1BD18A62C, Kind::Sixties, 0, 7000}, // '64 Invetero Coquette
    {0xD8AD81C94214C243, Kind::Sports, 0, 6000}, // Fathom FR36
    {0xD955DFF62D34D472, Kind::Luxury, 0, 6000}, // '20 Declasse Impaler
    {0xD97CB42A0C5CC67D, Kind::Sports, 0, 6000}, // Ascot Paragon
    {0xD9B8ECE077B55D68, Kind::ModernMuscle, 5, 6000}, // '92 Willard Grouse
    {0xD9DFB2A33DCC6CD0, Kind::Truck, 0}, // MTL Packer
    {0xDA58F0E6EFC40711, Kind::Sports, 0, 6500}, // Obey Animus
    {0xDDEF8843112B2F92, Kind::Truck, 0}, // Cartright Biff
    {0xDEAC79748CD8CB2C, Kind::Luxury, 0, 7500}, // Karin Contender
    {0xDFEDAFE6AF0544CA, Kind::Luxury, 0, 6500}, // Buckingham Jubilee
    {0xE0E74980BEB45423, Kind::OldSedan, 0}, // '59 Albany Devanity
    {0xE10EC77986103679, Kind::Luxury, 0, 6500}, // Albany Cavalcade XL
    {0xE1548070616D0EAA, Kind::LightClassic, 4}, // '73 Injection
    {0xE2DB600C92AC9F01, Kind::Supercar, 0, 7000}, // Granforma Zorrusso
    {0xE35F4C932B2E9C3F, Kind::Luxury, 0, 6500}, // Buckingham Windsor Drop
    {0xE37CF089BDAFE9F0, Kind::Sports, 0}, // Pfister Neon
    {0xE5735C4129014981, Kind::OldSedan, 3}, // '55 Vapid Stanier
    {0xE6D023B848F1A02C, Kind::OldPickup, 5, 7000}, // '84 Karin Rebel
    {0xEAA63C6E490A96D5, Kind::Luxury, 0, 7000}, // Declasse Granger 3600LX
    {0xEAAF21F38026627D, Kind::Sports, 0, 8500}, // Invetero Coquette
    {0xEBFC100021CE01E2, Kind::OldSedan, 0, 6000}, // '90 Willard Lasso
    {0xEFA16C1FC306C197, Kind::Truck, 0}, // '81 JoBuilt Phantom Custom
    {0xEFBDE46D13A6E565, Kind::OldPickup, 0, 5500}, // Brute Boxville
    {0xF061C09618DF81F2, Kind::Sports, 0, 6500}, // Pfister Comet S2
    {0xF1F7FF01F23FE089, Kind::Luxury, 0, 6000}, // Vapid Rumpo
    {0xF2126B1FE8E6E83C, Kind::Sports, 0}, // Coil Raiden
    {0xF213540D1A44A7F7, Kind::Sports, 0, 6000}, // Maibatsu Penumbra
    {0xF6A2671DB763F034, Kind::Luxury, 0, 5500}, // Karin Allander
    {0xF72D33977C9E3BBB, Kind::DirtBike, 0}, // Nagasaki Street Blazer
    {0xF859BABFBA9680C7, Kind::Economy, 0, 5500}, // Karin Intruder
    {0xF8725D4D916C3935, Kind::Luxury, 0, 7500}, // Vapid Montagne Pickup
    {0xFBE64412FD712CE6, Kind::Luxury, 0, 6000}, // Vapid Speedo
    {0xFC18BB001EEEAB2F, Kind::Sports, 0, 6500}, // Benefactor Schafter S
    {0xFC18EF4CCE88602D, Kind::Supercar, 0, 10000}, // Grotti Itali RSX
    {0xFD47A5EC186F2E11, Kind::Sports, 0, 5000}, // Albany V-STR
    {0xFD7543F31248CA3A, Kind::OldMuscle, 5, 6000}, // '82 Imponte Ruiner
    {0xFD9FB6022CD2E727, Kind::OldPickup, 0, 6200}, // '70 Vapid Riata
    {0xFDA9BEA1D416F987, Kind::DirtBike, 0}, // Mer-Can Blast
    {0xFDC2384703533C75, Kind::OldPickup, 0}, // '86 Declasse Rancher
    {0xFDF0D712CD97F52C, Kind::OldPickup, 5, 7500}, // '95 Annis Hellion
};

} // namespace

const CarEntry* cars(std::size_t& count) {
    count = std::size(kCars);
    return kCars;
}

const CarEntry* find_car(std::uint64_t model) {
    const auto* entry = std::lower_bound(std::begin(kCars), std::end(kCars), model, [](const CarEntry& e, std::uint64_t m) { return e.model < m; });
    return entry != std::end(kCars) && entry->model == model ? entry : nullptr;
}

} // namespace trans
