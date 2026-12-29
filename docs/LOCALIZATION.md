# TriForge editor languages

Product direction: **English by default**, Slovak as a first-class
option, and approximately 100 additional languages as optional localizations.
Engine data, entity names, file formats, stable editor IDs and runtime action
identifiers are language-independent.

M1 implementation:
- English and Slovak are built in (220 current editor strings), selected with
  the live Language/Jazyk dropdown. Stored user/project names are not translated.
- A complete optional Czech pack is supplied in `locales/cs.tflang`. Start the
  native editor with `--locale-pack locales/cs.tflang --language cs` to enable it.
  `--language sk` launches in Slovak; normal startup defaults to English.
- Up to 256 total language catalogs per process; repeat `--locale-pack PATH`
  for extra catalogs. Missing translations fall back to English; partial pack
  entries show translated/total counts. Catalogs are data, never scripts.
- Native font atlas includes Latin Extended A/B and requested translation
  characters from loaded packs. A suitable font with those glyphs is needed
  (`--font path.ttf`); complex shaping, RTL, supplementary-plane and CJK/other
  script rendering need independent verification before calling them supported.
- Technical renderer errors, path data, core runtime logs and OS dialogs are
  currently not translated; settings persistence and in-app catalog installation
  are future work. **100 translated languages are a roadmap target, not shipped.**

## Translation file format (UTF-8, max 128 KiB)

```
TFLANG 1
id=cs
name=Čeština
Save=Uložit
Undo=Zpět
```

Translate only the registered English keys (see `src/localization.cpp` and
the complete Czech reference pack). Catalogs reject duplicate IDs/keys,
unknown keys, malformed UTF-8, empty or overlong values, controls and ImGui
ID delimiters. English/Slovak cannot be overwritten by an optional pack.

## Verification

Linux C++20: catalog tests cover 220-key coverage, real Czech file,
English fallback, invalid/duplicate pack rejection and **128 synthetic
additional catalogs** (capacity verification, not real translations).
Actual ImGui pointer tests switch EN → SK → EN, create/undo and cancel a
localized replacement modal while preserving project content. Existing tool,
project, sample and picking tests pass. Diagnostic Slovak renderer screenshot
uses actual editor draw data and v0.5 CPU viewport; no native GPU/Windows/mobile
localization claims. Native host translation unit compiles with UTF-8 v0.6
platform header.
