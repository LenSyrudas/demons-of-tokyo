# rocketbox-avatars: attribution

**What:** Rigged 3D people: business, medical, police, fire, construction, pilots, sports, security, everyday adults.

**Created by:** Microsoft (Microsoft Rocketbox Avatar Library, Copyright (c) 2020 Microsoft). Original: https://github.com/microsoft/Microsoft-Rocketbox

**Converted to web-ready GLB by:** codepawl, in the Hugging Face dataset
[`codepawl/rocketbox-avatars-glb`](https://huggingface.co/datasets/codepawl/rocketbox-avatars-glb), mirrored here at revision
`0df5f539f8a243eca03e3eff5ef0e0297059e381`. Their original card is kept as `SOURCE_README.md`.

**License:** MIT. The full text is in `LICENSE` (and `LICENSES.md`, from the source).

**What we kept:** 105 items, tiers: `objects/`, `lods/`, `mobile/`, `collision/`.
Kept item names start with: `business-`, `chef-`, `construction-`, `delivery-`, `female-`, `fire-`, `gardener-`, `male-`, `medical-`, `military-`, `pilot-`, `police-`, `security-`, `sports-`, `wood-`.
Excluded: `female-adult-10`, `female-adult-16`, `male-adult-19`, `male-adult-21`, `sports-female-01`, `sports-male-01`. Decided 2026-11-20: religious/culturally specific dress (female-adult-10, female-adult-16, male-adult-19, male-adult-21) is excluded so no model can cast those characters as spies or enemies in a satire with cartoon violence; swimwear (sports-female-01, sports-male-01) doesn't fit city streets.

**What we changed:** nothing in the files themselves. `metadata.jsonl` is filtered to
the items kept; rows still point at upstream tiers (`engine/`, `thumbs/`, `objects_ktx2/`)
that aren't mirrored here, and those remain available in the source dataset.

**Note for three.js:** `objects/` files use meshopt compression. Call
`gltfLoader.setMeshoptDecoder(MeshoptDecoder)` (from `three/addons/libs/meshopt_decoder.module.js`).
