# Was nicht im Git liegt und wie es zurückkommt

Stand 2026-11-04 (nach U2). Diese Ordner sind groß und stehen in `.gitignore`:

| Ordner | Größe | Quelle |
|---|---|---|
| `Content/Ash/Shared/BaseAssets` (früher `Dreamrise_UMSE/Assets`, `Demo`, `Animations`, `Audio`) | 7,5 GB | **Sicherung** `H:/ASH_Sicherung/Ash/Shared/BaseAssets/` (U2 im Editor verschoben, Pfade umgeschrieben, die UMPS-ZIP passt nicht mehr) |
| `Content/MetaHumans` | 1,8 GB | **Sicherung** `H:/ASH_Sicherung/MetaHumans/` (seit U2, `Face_AnimBP` neu gespeichert) |
| `Content/Vendor/HouseForge_01` | 4,9 GB | **Sicherung** `H:/ASH_Sicherung/Vendor/` (im Editor verschoben, die ZIP allein passt nicht mehr: Pfade wurden umgeschrieben) |
| `Content/Vendor/` übrige Pakete (ArtisanToolsPack, Brushify, UltimateFarming, Ship, MedievalAlchemist, B3D, Quixel_Bow_Wood_01, DynamicVolumetricSky, MedievalGameEnvironment, Sketchfab, Modular_MedievalTown_WI, ScavengersLootPack, Longsword, Dungeon, Weapon_Pack, MAEOakForest; nur die Dateien, die Ash-Gegenstände brauchen) | 1,8 GB | **Sicherung** `H:/ASH_Sicherung/Vendor/` (U3a, 05.11.), Quelle `G:/Game/Ash/Content/Vendor/`, Liste `G:/Game/Tools/ash_tables/u3_assets.py` |

Wiederherstellen: Ordner bei geschlossenem Editor an dieselbe Stelle kopieren.
Wer etwas in diesen Ordnern ändert, muss die Sicherung erneuern oder den Ordner ins Git holen.
