# Was nicht im Git liegt und wie es zurückkommt

Stand 2026-11-04. Diese Ordner sind groß und stehen in `.gitignore`:

| Ordner | Größe | Quelle |
|---|---|---|
| `Content/Dreamrise_UMSE/Assets`, `Demo`, `Animations`, `Audio` | ~8 GB | UMPS-ZIP (`C:/Users/s7eve/Downloads/Neuer Ordner/Ok/tamplet/Ultimate Multiplayer Survival Engine 5.8/`), unverändert |
| `Content/MetaHumans` | 1,8 GB | dieselbe UMPS-ZIP, unverändert |
| `Content/Vendor/HouseForge_01` | 4,9 GB | **Sicherung** `H:/ASH_Sicherung/Vendor/` (im Editor verschoben, die ZIP allein passt nicht mehr: Pfade wurden umgeschrieben) |
| `Plugins/AdvancedSessions.rar` | klein | UMPS-ZIP |

Wiederherstellen: Ordner bei geschlossenem Editor an dieselbe Stelle kopieren.
Wer etwas in diesen Ordnern ändert, muss die Sicherung erneuern oder den Ordner ins Git holen.
