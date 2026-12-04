# Third-Party Notices

EchoTrace incorporates or uses the following open-source third-party software components.
All C/C++ third-party dependencies are pinned to immutable commits and stored under `third_party/` (see `third_party/MANIFEST.json`).

---

## 1. Vendored C / C++ Dependencies (`third_party/`)

### `tree-sitter` (`v0.27.2`)
- **Repository:** https://github.com/tree-sitter/tree-sitter
- **Pinned Commit:** `3fb7be49145acfb07e33b61ed5689e2b6771b2e9`
- **Tarball SHA-256:** `fc5fd4dbca1149231c8a9d87a39fbb9ead00cb21bbfc60778b1c8d727f732945`
- **License:** MIT License (`third_party/tree-sitter/LICENSE`), plus Unicode/ICU notice (`third_party/tree-sitter/lib/src/unicode/LICENSE`).

### `tree-sitter-c` (`v0.24.2`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-c
- **Pinned Commit:** `b780e47fc780ddc8da13afa35a3f4ed5c157823d`
- **Tarball SHA-256:** `dc3979e40fce678c27273ba8ab93b48b5acd6b91d1dfde6a4451222d366d689f`
- **License:** MIT License (`third_party/tree-sitter-c/LICENSE`).

### `tree-sitter-cpp` (`v0.23.4`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-cpp
- **Pinned Commit:** `f41e1a044c8a84ea9fa8577fdd2eab92ec96de02`
- **Tarball SHA-256:** `ad4b9b56602e9b14082637988f0042521006819960ed8c308bc24ded9ceb9331`
- **License:** MIT License (`third_party/tree-sitter-cpp/LICENSE`).

### `tree-sitter-python` (`v0.25.0`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-python
- **Pinned Commit:** `293fdc02038ee2bf0e2e206711b69c90ac0d413f`
- **Tarball SHA-256:** `b74d8ba6730535354175436208fe1452fd464f235263959ca40b8bf32cb23dc6`
- **License:** MIT License (`third_party/tree-sitter-python/LICENSE`).

### `tree-sitter-java` (`v0.23.5`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-java
- **Pinned Commit:** `94703d5a6bed02b98e438d7cad1136c01a60ba2c`
- **Tarball SHA-256:** `39dea56cc3bb5fb1658f79b195a92b6f08885886bca636adf2dc6243af641c47`
- **License:** MIT License (`third_party/tree-sitter-java/LICENSE`).

### `tree-sitter-javascript` (`v0.25.0`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-javascript
- **Pinned Commit:** `44c892e0be055ac465d5eeddae6d3e194424e7de`
- **Tarball SHA-256:** `a13fa28148e41bb939b2c2b8cd73c4b4295273b70cbac55a7a589020f52b9611`
- **License:** MIT License (`third_party/tree-sitter-javascript/LICENSE`).

### `tree-sitter-typescript` (`v0.23.2`)
- **Repository:** https://github.com/tree-sitter/tree-sitter-typescript
- **Pinned Commit:** `f975a621f4e7f532fe322e13c4f79495e0a7b2e7`
- **Tarball SHA-256:** `4de2e82e557810eecb93cb3b31fbb3bd28ba4c91ba9a6c6164bcaa074125b7b5`
- **License:** MIT License (`third_party/tree-sitter-typescript/LICENSE`).

### `nlohmann/json` (`v3.11.3`)
- **Repository:** https://github.com/nlohmann/json
- **Pinned Commit:** `9cca280a4d0ccf0c08f47a99aa71d1b0e52f8d03`
- **Tarball SHA-256:** `0dbc5e40a01ff142e7e68c03e85247a4dcede2f592d12d3677dee3664d17975a`
- **License:** MIT License (`third_party/nlohmann-json/LICENSE.MIT`).

---

## 2. Node.js Backend Dependencies (`web/backend/package.json`)

- `better-sqlite3` `12.11.1` (MIT)
- `cors` `2.8.6` (MIT)
- `express` `4.22.3` (MIT)
- `helmet` `8.3.0` (MIT)
- `multer` `2.5.0` (MIT)
- DevDependency: `supertest` `7.2.2` (MIT)

---

## 3. Node.js Frontend Dependencies (`web/frontend/package.json`)

- `cytoscape` `3.35.0` (MIT)
- `lucide-react` `1.87.0` (ISC)
- `react` `18.3.1` & `react-dom` `18.3.1` (MIT)
- DevDependencies: `vite` `6.4.6` (MIT), `@vitejs/plugin-react` `4.7.0` (MIT), `typescript` `5.7.3` (Apache-2.0), `vitest` `5.1.2` (MIT), `@testing-library/react` `16.3.3` (MIT), `@testing-library/jest-dom` `6.9.1` (MIT), `jsdom` `25.0.1` (MIT)
