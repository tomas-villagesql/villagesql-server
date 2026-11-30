// Copyright (c) 2026 VillageSQL Contributors
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License, version 2.0,
// as published by the Free Software Foundation.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License, version 2.0, for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software
// Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301  USA

// vsql_index_test extension: exercises the preview custom index builder API
// (vsql::preview_index_builder) through a no-op DUMMY_HNSW index type.
//
// NOTE: This is an internal testing tool, not an example of how to write a
// VillageSQL extension. For guidance on writing extensions, see the examples
// under villagesql/examples/ and the SDK documentation.
//
// This extension defines:
//
//   DUMMY_VECTOR  - A fixed 4-element float32 custom type. Codec stubs always
//                   produce/return "[0,0,0,0]". Exercises make_type.
//
//   DUMMY_HNSW    - A no-op custom index type that registers all 12 required
//                   lifecycle, DML, and scan hooks as stubs. Every operation
//                   succeeds immediately without doing any real work. Exercises
//                   the full make_index_type builder and validates that
//                   IndexTypeDesc::build() accepts a fully-wired descriptor.
//
//   dummy_hnsw_l2 - An index profile binding DUMMY_HNSW to the DUMMY_VECTOR
//                   type with two bindings: dummy_l2_distance (fn_id=1, a
//                   SQL-visible with_function()) and dummy_helper_fn (fn_id=1
//                   in the independent helpers sequence, an internal-only
//                   with_helper()). Exercises IndexProfileBuilder's
//                   with_function<Desc>()/with_helper<Desc>() templates.
//                   Declares ASC ordering and is the default profile.
//
//   dummy_profile_hnsw_desc, dummy_profile_hnsw_none
//                 - Non-default profiles with the same bindings, declaring DESC
//                   and NONE ordering, for tests that need a non-default
//                   profile or another ordering.
//
//   dummy_l2_distance - A stub SQL VDF (DUMMY_VECTOR, DUMMY_VECTOR -> REAL)
//                       registered via make_func, .func(), and
//                       with_function<DUMMY_L2_FN>(). Exercises the
//                       with_function() compile-time checks.
//
//   dummy_helper_fn   - A stub index function (DUMMY_VECTOR -> REAL) registered
//                       via make_index_function and
//                       with_helper<DUMMY_HELPER_FN>().
//
//   dummy_type_text - A variable-length type holding up to 64 bytes of text
//                     as it is, so a test can see which value it gets back.
//
//   dummy_index_mem, dummy_index_mem_nokey
//                 - Index types storing row references (HAS_ROW_REF) that
//                   keep their entries in memory, for tests of what a scan
//                   returns. dummy_index_mem keeps the key values and returns
//                   them from fetch; dummy_index_mem_nokey declares
//                   NO_KEY_DATA, so the server reads every row it returns.
//
//   dummy_profile_mem, dummy_profile_mem_nokey
//                 - Default profiles binding them to dummy_type_text, with
//                   the ORDER function dummy_text_distance, which returns 0
//                   for any two values.

#include <villagesql/preview/index_builder.h>
#include <villagesql/vsql.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

using namespace vsql::preview_index_builder;

using vsql::preview_storage::MtrCtx;
using vsql::preview_storage::Segment;
using vsql::preview_storage::Space;

// Options parsed from WITH (...) at CREATE INDEX time.
// Passed as index_ctx->options during create(); available via index_ctx in
// every call.
struct DummyHNSWOptions {
  uint32_t M = 16;
  uint32_t ef_construction = 200;
};

// Per-index dummy state. No real data is stored.
struct DummyHNSWCtx {};

using Ctx = Index::StorageCtx<DummyHNSWCtx>;

// A minimal stub cursor. begin() sets *cursor to point at this; end() frees it.
struct DummyCursor {};

// ============================================================================
// Lifecycle stubs
// ============================================================================

static bool dummy_create(Ctx * /*ctx*/, const Index & /*index*/,
                         Space::Ref /*space_ref*/, Segment::TrxRef /*trx_ref*/,
                         char * /*err*/, uint32_t /*err_len*/) {
  return false;
}

static bool dummy_drop(Ctx * /*ctx*/, const Index & /*index*/,
                       Segment::TrxRef /*trx_ref*/, char * /*err*/,
                       uint32_t /*err_len*/) {
  return false;
}

static bool dummy_load(Ctx * /*ctx*/, const Index & /*index*/,
                       Index::StorageRef /*storage_ref*/, char * /*err*/,
                       uint32_t /*err_len*/) {
  return false;
}

// ============================================================================
// DML stubs
// ============================================================================

static bool dummy_insert(Ctx * /*ctx*/, const Index & /*index*/,
                         Segment::TrxRef /*trx_ref*/,
                         IndexScanKey::KeyPartData * /*key_columns*/,
                         IndexScanKey::KeyPartData * /*pkey_columns*/,
                         IndexScanKey::KeyPartRef * /*key_ref*/, char * /*err*/,
                         uint32_t /*err_len*/) {
  return false;
}

static bool dummy_mark_delete(Ctx * /*ctx*/, const Index & /*index*/,
                              Segment::TrxRef /*trx_ref*/,
                              IndexScanKey::KeyPartRef * /*key_ref*/,
                              IndexScanKey::KeyPartData * /*key_columns*/,
                              IndexScanKey::KeyPartData * /*pkey_columns*/,
                              bool /*delete_mark*/, char * /*err*/,
                              uint32_t /*err_len*/) {
  return false;
}

static bool dummy_purge(Ctx * /*ctx*/, const Index & /*index*/,
                        Segment::TrxRef /*trx_ref*/,
                        IndexScanKey::KeyPartRef * /*key_ref*/,
                        IndexScanKey::KeyPartData * /*key_columns*/,
                        IndexScanKey::KeyPartData * /*pkey_columns*/,
                        char * /*err*/, uint32_t /*err_len*/) {
  return false;
}

// ============================================================================
// Scan stubs
// ============================================================================

static bool dummy_begin(Ctx * /*ctx*/, const Index & /*index*/,
                        MtrCtx::Ref /*mctx*/,
                        const IndexScanDesc & /*scan_desc*/,
                        Index::Cursor *cursor, bool *eof, char * /*err*/,
                        uint32_t /*err_len*/) {
  *cursor = new DummyCursor{};
  *eof = true;
  return false;
}

static bool dummy_position(Index::Cursor /*cursor*/, Index::CursorOp /*op*/,
                           bool *eof, char * /*err*/, uint32_t /*err_len*/) {
  *eof = true;
  return false;
}

static bool dummy_fetch(Index::Cursor /*cursor*/,
                        IndexScanKey::KeyPartRef * /*key_ref*/,
                        IndexScanKey::KeyPartRef * /*key_column_refs*/,
                        IndexScanKey::KeyPartData * /*key_columns*/,
                        IndexScanKey::KeyPartData * /*pkey_columns*/,
                        Segment::TrxRef * /*trx_ref*/, char * /*err*/,
                        uint32_t /*err_len*/) {
  return false;
}

static bool dummy_validate(Index::Cursor /*cursor*/,
                           Segment::TrxRef /*trx_ref*/, bool *valid,
                           char * /*err*/, uint32_t /*err_len*/) {
  *valid = true;
  return false;
}

static bool dummy_save(Index::Cursor /*cursor*/, char * /*err*/,
                       uint32_t /*err_len*/) {
  return false;
}

static bool dummy_restore(Index::Cursor /*cursor*/, MtrCtx::Ref /*mctx*/,
                          bool *eof, char * /*err*/, uint32_t /*err_len*/) {
  *eof = true;
  return false;
}

static void dummy_end(Index::Cursor *cursor) {
  delete static_cast<DummyCursor *>(*cursor);
  *cursor = nullptr;
}

// ============================================================================
// Index type registration
// ============================================================================

static constexpr const char kDummyVECTOR[] = "dummy_type_vector";

static constexpr const char kDummyHNSW[] = "dummy_index_hnsw";
static constexpr const char kDummyProfileL2[] = "dummy_profile_hnsw_l2";
static constexpr const char kDummyProfileDesc[] = "dummy_profile_hnsw_desc";
static constexpr const char kDummyProfileNone[] = "dummy_profile_hnsw_none";

static constexpr const char kDummyHNSWFunc1[] = "dummy_l2_distance";
static constexpr const char kDummyHNSWFunc2[] = "dummy_helper_fn";

// ============================================================================
// Vector type codec stubs (fixed 4-element float32, always returns "[0,0,0,0]")
// ============================================================================

template <size_t N>
inline constexpr int64_t DECODE_BUFFER_SIZE = static_cast<int64_t>(N);

static void vector_from_string(std::string_view /*from*/,
                               vsql::CustomResult out) {
  vsql::Span<unsigned char> buf = out.buffer();
  if (buf.size() < 16) {
    out.error("buffer too small");
    return;
  }
  memset(buf.data(), 0, 16);
  out.set_length(16);
}

static void vector_to_string(vsql::CustomArg /*in*/, vsql::StringResult out) {
  out.set(std::string_view("[0,0,0,0]"));
}

static int vector_compare(vsql::CustomArg /*a*/, vsql::CustomArg /*b*/) {
  return 0;
}

constexpr auto DUMMY_VECTOR =
    vsql::make_type<kDummyVECTOR>()
        // Data length related functions
        .persisted_length(16)
        .max_decode_buffer_length(DECODE_BUFFER_SIZE<256>)

        // Data conversion and compare
        .from_string<&vector_from_string>()
        .to_string<&vector_to_string>()
        .compare<&vector_compare>()
        .intrinsic_default_str("[0,0,0,0]")
        .build();

// Parse WITH (...) options for DUMMY_HNSW. Accepts "M" and "ef_construction".
static bool dummy_parse_options(const vef_index_param_t *params, uint32_t count,
                                DummyHNSWOptions *out, char *error_msg,
                                uint32_t error_msg_len) {
  *out = DummyHNSWOptions{};
  for (uint32_t i = 0; i < count; ++i) {
    const char *key = params[i].key;
    const char *val = params[i].value;
    char *end;
    if (strcmp(key, "m") == 0) {
      unsigned long v = strtoul(val, &end, 10);
      if (*end != '\0' || v == 0 || v > 65536) {
        snprintf(error_msg, error_msg_len,
                 "M must be a positive integer <= 65536, got '%s'", val);
        return true;
      }
      out->M = static_cast<uint32_t>(v);
    } else if (strcmp(key, "ef_construction") == 0) {
      unsigned long v = strtoul(val, &end, 10);
      if (*end != '\0' || v == 0) {
        snprintf(error_msg, error_msg_len,
                 "ef_construction must be a positive integer, got '%s'", val);
        return true;
      }
      out->ef_construction = static_cast<uint32_t>(v);
    } else if (strcmp(key, "label") != 0 && strcmp(key, "mode") != 0) {
      snprintf(error_msg, error_msg_len, "unknown option '%s'", key);
      return true;
    }
  }
  return false;
}

// Build the index type descriptor. This validates at compile time that all 12
// hooks are wired, capabilities is non-zero, and storage_props declares at
// least one reference type.
// clang-format off
static constexpr auto DUMMY_HNSW_INDEX =
    make_index_type<kDummyHNSW, DummyHNSWCtx>()
        .lifecycle()
            .create<&dummy_create>()
            .load<&dummy_load>()
            .drop<&dummy_drop>()

        .dml()
            .insert<&dummy_insert>()
            .mark_delete<&dummy_mark_delete>()
            .purge<&dummy_purge>()

        .scan()
            .begin<&dummy_begin>()
            .position<&dummy_position>()
            .fetch<&dummy_fetch>()
            .validate<&dummy_validate>()
            .save<&dummy_save>()
            .restore<&dummy_restore>()
            .end<&dummy_end>()

        .global()
            .capabilities(Index::Support::KNN)
            .storage_props(Index::Storage::HAS_COLUMN_REF | Index::Storage::REF_LOOKUP)
            .options<DummyHNSWOptions, &dummy_parse_options>()

        .build();
// clang-format on

// ============================================================================
// Index function (stub)
// ============================================================================
static void dummy_l2_distance_impl(vsql::CustomArg /*a*/, vsql::CustomArg /*b*/,
                                   vsql::RealResult out) {
  out.set(0.0);
}

static void dummy_helper_fn_impl(vsql::CustomArg /*a*/, vsql::RealResult out) {
  out.set(0.0);
}

// DUMMY_L2_FN is a normal SQL VDF: it is registered as a callable SQL
// function via .func() below, and the SAME object is bound into the profile
// via with_function<DUMMY_L2_FN>() so the optimizer can recognize calls to it
// as index-scan-eligible.
static constexpr auto DUMMY_L2_FN =
    vsql::make_func<&dummy_l2_distance_impl>(kDummyHNSWFunc1)
        .returns(vsql::REAL)
        .param(DUMMY_VECTOR)
        .param(DUMMY_VECTOR)
        .deterministic()
        .build();

static constexpr auto DUMMY_HELPER_FN =
    make_index_function<&dummy_helper_fn_impl>(kDummyHNSWFunc2)
        .returns(vsql::REAL)
        .param(DUMMY_VECTOR)
        .deterministic()
        .build();

// ============================================================================
// Index profile
// ============================================================================

static const auto DUMMY_HNSW_L2_PROFILE =
    make_index_profile(kDummyProfileL2)
        .for_type(kDummyVECTOR)
        .using_index(kDummyHNSW)
        .with_function<DUMMY_L2_FN>(1, FunctionKind::Order)
        .with_helper<DUMMY_HELPER_FN>(1)
        .ordering(Index::Ordering::ASC)
        .default_for_type(true)
        .build();

static const auto DUMMY_HNSW_DESC_PROFILE =
    make_index_profile(kDummyProfileDesc)
        .for_type(kDummyVECTOR)
        .using_index(kDummyHNSW)
        .with_function<DUMMY_L2_FN>(1, FunctionKind::Order)
        .with_helper<DUMMY_HELPER_FN>(1)
        .ordering(Index::Ordering::DESC)
        .build();

static const auto DUMMY_HNSW_NONE_PROFILE =
    make_index_profile(kDummyProfileNone)
        .for_type(kDummyVECTOR)
        .using_index(kDummyHNSW)
        .with_function<DUMMY_L2_FN>(1, FunctionKind::Order)
        .with_helper<DUMMY_HELPER_FN>(1)
        .ordering(Index::Ordering::NONE)
        .build();

// dummy_type_text: up to kDummyTextMax bytes, stored as they are. The server
// requires a value of at least one byte, so the empty string is refused, and
// the intrinsic default is "-".
static constexpr const char kDummyTextType[] = "dummy_type_text";
static constexpr int64_t kDummyTextMax = 64;

static void text_from_string(std::string_view from, vsql::CustomResult out) {
  if (from.empty() || from.size() > static_cast<size_t>(kDummyTextMax)) {
    out.error("dummy_type_text: length must be 1 to 64 bytes");
    return;
  }
  memcpy(out.buffer().data(), from.data(), from.size());
  out.set_length(from.size());
}

static void text_to_string(vsql::CustomArg in, vsql::StringResult out) {
  const auto v = in.value();
  out.set(std::string_view(reinterpret_cast<const char *>(v.data()), v.size()));
}

static int text_compare(vsql::CustomArg a, vsql::CustomArg b) {
  const auto va = a.value();
  const auto vb = b.value();
  const size_t n = va.size() < vb.size() ? va.size() : vb.size();
  const int c = n == 0 ? 0 : memcmp(va.data(), vb.data(), n);
  if (c != 0) return c;
  if (va.size() == vb.size()) return 0;
  return va.size() < vb.size() ? -1 : 1;
}

constexpr auto DUMMY_TEXT = vsql::make_type<kDummyTextType>()
                                .variable_length_type()
                                .max_persisted_length(kDummyTextMax)
                                .max_decode_buffer_length(kDummyTextMax)
                                .from_string<&text_from_string>()
                                .to_string<&text_to_string>()
                                .compare<&text_compare>()
                                .intrinsic_default_str("-")
                                .build();

static void dummy_text_distance_impl(vsql::CustomArg /*a*/,
                                     vsql::CustomArg /*b*/,
                                     vsql::RealResult out) {
  out.set(0.0);
}

static constexpr auto DUMMY_TEXT_DISTANCE_FN =
    vsql::make_func<&dummy_text_distance_impl>("dummy_text_distance")
        .returns(vsql::REAL)
        .param(DUMMY_TEXT)
        .param(DUMMY_TEXT)
        .deterministic()
        .build();

// dummy_index_mem and dummy_index_mem_nokey keep their entries in memory, in
// insertion order. A scan returns every live entry in that order, without
// MVCC: tests use one session and commit before they read. Entries are lost
// when the index is unloaded.
struct MemEntry {
  std::vector<std::string> pk;
  std::string key;
  Segment::TrxRef trx = 0;
  bool deleted = false;
};

struct MemIndex {
  std::mutex mutex;
  std::vector<MemEntry> entries;
};

using MemCtx = Index::StorageCtx<MemIndex>;

// The live entries when the scan began.
struct MemCursor {
  std::vector<MemEntry> entries;
  size_t pos = 0;
};

static bool mem_create(MemCtx * /*ctx*/, const Index & /*index*/,
                       Space::Ref /*space_ref*/, Segment::TrxRef /*trx_ref*/,
                       char * /*err*/, uint32_t /*err_len*/) {
  return false;
}

static bool mem_drop(MemCtx * /*ctx*/, const Index & /*index*/,
                     Segment::TrxRef /*trx_ref*/, char * /*err*/,
                     uint32_t /*err_len*/) {
  return false;
}

static bool mem_load(MemCtx * /*ctx*/, const Index & /*index*/,
                     Index::StorageRef /*storage_ref*/, char * /*err*/,
                     uint32_t /*err_len*/) {
  return false;
}

static std::vector<std::string> mem_pk(const Index &index,
                                       const IndexScanKey::KeyPartData *pk) {
  std::vector<std::string> out;
  for (uint32_t i = 0; i < index.get_primary_num_key_cols(); i++) {
    out.emplace_back(reinterpret_cast<const char *>(pk[i].data), pk[i].length);
  }
  return out;
}

static bool mem_insert(MemCtx *ctx, const Index &index, Segment::TrxRef trx_ref,
                       IndexScanKey::KeyPartData *key_columns,
                       IndexScanKey::KeyPartData *pkey_columns,
                       IndexScanKey::KeyPartRef * /*key_ref*/, char * /*err*/,
                       uint32_t /*err_len*/) {
  if (key_columns[0].data == nullptr) return false;
  MemEntry entry;
  entry.pk = mem_pk(index, pkey_columns);
  entry.key.assign(reinterpret_cast<const char *>(key_columns[0].data),
                   key_columns[0].length);
  entry.trx = trx_ref;
  std::lock_guard<std::mutex> guard(ctx->user()->mutex);
  ctx->user()->entries.push_back(std::move(entry));
  return false;
}

static bool mem_mark_delete(MemCtx *ctx, const Index &index,
                            Segment::TrxRef /*trx_ref*/,
                            IndexScanKey::KeyPartRef * /*key_ref*/,
                            IndexScanKey::KeyPartData * /*key_columns*/,
                            IndexScanKey::KeyPartData *pkey_columns,
                            bool delete_mark, char * /*err*/,
                            uint32_t /*err_len*/) {
  const std::vector<std::string> pk = mem_pk(index, pkey_columns);
  std::lock_guard<std::mutex> guard(ctx->user()->mutex);
  for (MemEntry &e : ctx->user()->entries) {
    if (e.pk == pk && e.deleted != delete_mark) {
      e.deleted = delete_mark;
      break;
    }
  }
  return false;
}

static bool mem_purge(MemCtx *ctx, const Index &index,
                      Segment::TrxRef /*trx_ref*/,
                      IndexScanKey::KeyPartRef * /*key_ref*/,
                      IndexScanKey::KeyPartData * /*key_columns*/,
                      IndexScanKey::KeyPartData *pkey_columns, char * /*err*/,
                      uint32_t /*err_len*/) {
  const std::vector<std::string> pk = mem_pk(index, pkey_columns);
  std::lock_guard<std::mutex> guard(ctx->user()->mutex);
  std::vector<MemEntry> &entries = ctx->user()->entries;
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [&pk](const MemEntry &e) {
                                 return e.deleted && e.pk == pk;
                               }),
                entries.end());
  return false;
}

static bool mem_begin(MemCtx *ctx, const Index & /*index*/,
                      MtrCtx::Ref /*mctx*/, const IndexScanDesc & /*scan_desc*/,
                      Index::Cursor *cursor, bool *eof, char * /*err*/,
                      uint32_t /*err_len*/) {
  auto *c = new MemCursor{};
  {
    std::lock_guard<std::mutex> guard(ctx->user()->mutex);
    for (const MemEntry &e : ctx->user()->entries) {
      if (!e.deleted) c->entries.push_back(e);
    }
  }
  *cursor = c;
  *eof = c->entries.empty();
  return false;
}

static bool mem_position(Index::Cursor cursor, Index::CursorOp /*op*/,
                         bool *eof, char * /*err*/, uint32_t /*err_len*/) {
  auto *c = static_cast<MemCursor *>(cursor);
  c->pos++;
  *eof = c->pos >= c->entries.size();
  return false;
}

// Fills the primary key and the inserting transaction. With KeepKey it also
// returns the key value. Without it, the index declares NO_KEY_DATA and the
// server must not use key_columns, so it is set to a value that is in no row:
// a row built from it would show "not from the row".
template <bool KeepKey>
static bool mem_fetch(Index::Cursor cursor,
                      IndexScanKey::KeyPartRef * /*key_ref*/,
                      IndexScanKey::KeyPartRef * /*key_column_refs*/,
                      IndexScanKey::KeyPartData *key_columns,
                      IndexScanKey::KeyPartData *pkey_columns,
                      Segment::TrxRef *trx_ref, char * /*err*/,
                      uint32_t /*err_len*/) {
  static constexpr char kNotFromRow[] = "not from the row";
  const auto *c = static_cast<const MemCursor *>(cursor);
  const MemEntry &e = c->entries[c->pos];
  for (size_t i = 0; i < e.pk.size(); i++) {
    pkey_columns[i] = {reinterpret_cast<const unsigned char *>(e.pk[i].data()),
                       static_cast<uint32_t>(e.pk[i].size())};
  }
  if (KeepKey) {
    key_columns[0] = {reinterpret_cast<const unsigned char *>(e.key.data()),
                      static_cast<uint32_t>(e.key.size())};
  } else {
    key_columns[0] = {reinterpret_cast<const unsigned char *>(kNotFromRow),
                      static_cast<uint32_t>(sizeof(kNotFromRow) - 1)};
  }
  if (trx_ref != nullptr) *trx_ref = e.trx;
  return false;
}

static bool mem_validate(Index::Cursor /*cursor*/, Segment::TrxRef /*trx_ref*/,
                         bool *valid, char * /*err*/, uint32_t /*err_len*/) {
  *valid = true;
  return false;
}

static bool mem_save(Index::Cursor /*cursor*/, char * /*err*/,
                     uint32_t /*err_len*/) {
  return false;
}

static bool mem_restore(Index::Cursor cursor, MtrCtx::Ref /*mctx*/, bool *eof,
                        char * /*err*/, uint32_t /*err_len*/) {
  const auto *c = static_cast<const MemCursor *>(cursor);
  *eof = c->pos >= c->entries.size();
  return false;
}

static void mem_end(Index::Cursor *cursor) {
  delete static_cast<MemCursor *>(*cursor);
  *cursor = nullptr;
}

static constexpr const char kDummyMem[] = "dummy_index_mem";
static constexpr const char kDummyMemNoKey[] = "dummy_index_mem_nokey";

// clang-format off
static constexpr auto DUMMY_MEM_INDEX =
    make_index_type<kDummyMem, MemIndex>()
        .lifecycle()
            .create<&mem_create>()
            .load<&mem_load>()
            .drop<&mem_drop>()

        .dml()
            .insert<&mem_insert>()
            .mark_delete<&mem_mark_delete>()
            .purge<&mem_purge>()

        .scan()
            .begin<&mem_begin>()
            .position<&mem_position>()
            .fetch<&mem_fetch<true>>()
            .validate<&mem_validate>()
            .save<&mem_save>()
            .restore<&mem_restore>()
            .end<&mem_end>()

        .global()
            .capabilities(Index::Support::KNN)
            .storage_props(Index::Storage::HAS_ROW_REF)

        .build();

static constexpr auto DUMMY_MEM_NOKEY_INDEX =
    make_index_type<kDummyMemNoKey, MemIndex>()
        .lifecycle()
            .create<&mem_create>()
            .load<&mem_load>()
            .drop<&mem_drop>()

        .dml()
            .insert<&mem_insert>()
            .mark_delete<&mem_mark_delete>()
            .purge<&mem_purge>()

        .scan()
            .begin<&mem_begin>()
            .position<&mem_position>()
            .fetch<&mem_fetch<false>>()
            .validate<&mem_validate>()
            .save<&mem_save>()
            .restore<&mem_restore>()
            .end<&mem_end>()

        .global()
            .capabilities(Index::Support::KNN)
            .storage_props(Index::Storage::HAS_ROW_REF |
                           Index::Storage::NO_KEY_DATA)

        .build();
// clang-format on

static const auto DUMMY_MEM_PROFILE =
    make_index_profile("dummy_profile_mem")
        .for_type(kDummyTextType)
        .using_index(kDummyMem)
        .with_function<DUMMY_TEXT_DISTANCE_FN>(1, FunctionKind::Order)
        .ordering(Index::Ordering::ASC)
        .default_for_type(true)
        .build();

static const auto DUMMY_MEM_NOKEY_PROFILE =
    make_index_profile("dummy_profile_mem_nokey")
        .for_type(kDummyTextType)
        .using_index(kDummyMemNoKey)
        .with_function<DUMMY_TEXT_DISTANCE_FN>(1, FunctionKind::Order)
        .ordering(Index::Ordering::ASC)
        .default_for_type(true)
        .build();

// ============================================================================
// Extension entry point
// ============================================================================

static auto INDEX_TYPE = vsql::preview_index_builder::IndexTypeCapability()
                             .index_type(DUMMY_HNSW_INDEX)
                             .index_type(DUMMY_MEM_INDEX)
                             .index_type(DUMMY_MEM_NOKEY_INDEX);
static auto INDEX_PROFILE =
    vsql::preview_index_builder::IndexProfileCapability()
        .index_profile(DUMMY_HNSW_L2_PROFILE)
        .index_profile(DUMMY_HNSW_DESC_PROFILE)
        .index_profile(DUMMY_HNSW_NONE_PROFILE)
        .index_profile(DUMMY_MEM_PROFILE)
        .index_profile(DUMMY_MEM_NOKEY_PROFILE);

VEF_GENERATE_ENTRY_POINTS(vsql::make_extension()
                              .func(DUMMY_L2_FN)
                              .func(DUMMY_TEXT_DISTANCE_FN)
                              .with(INDEX_TYPE)
                              .with(INDEX_PROFILE)
                              .type(DUMMY_VECTOR)
                              .type(DUMMY_TEXT))
