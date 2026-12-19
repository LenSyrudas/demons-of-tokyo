# trees-polyhaven: attribution

**What:** High-detail realistic broadleaf trees (`tree_ph_island_a`, `tree_ph_island_b`).

**Source:** Poly Haven (https://polyhaven.com) — CC0 1.0 Universal (public domain, no attribution required).

| Engine model | Poly Haven asset | Source | License |
|---|---|---|---|
| tree_ph_island_a | Island Tree 01 | https://polyhaven.com/a/island_tree_01 | CC0 1.0 |
| tree_ph_island_b | Island Tree 02 | https://polyhaven.com/a/island_tree_02 | CC0 1.0 |

**What we changed:** imported the 1K glTF packages in Blender 5.1, reduced geometry for real-time use. Hero variants (`tree_ph_island_a/b`): kept a random 7% of leaf clusters intact, decimated trunk/branches to 15%/3%. Far variants (`tree_ph_island_a_far/b_far`): kept 1.6% of leaf clusters, branches 1.8%, trunk 8%. Exported plain GLB files under `models/real/trees/`. Unreal imports them as static meshes with Nanite disabled so the leaf triangles render; leaf material is rebuilt as a two-sided opaque textured material using the original leaf diffuse/normal maps (`M_PHLeavesAOpaque`, `M_PHLeavesBOpaque`).
