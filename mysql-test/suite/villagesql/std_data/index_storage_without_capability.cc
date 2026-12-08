// Copyright (c) 2026 VillageSQL Contributors
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, see <https://www.gnu.org/licenses/>.

// An index type whose create hook creates a segment through the storage
// functions of its storage context. The extension registers no capability for
// storage. The other hooks are the stubs of index_build_common.h.

#include "index_build_common.h"

#include <cstdio>
#include <cstring>
#include <string_view>

using namespace vsql::preview_index_builder;
using vsql::preview_storage::Error;
using vsql::preview_storage::Segment;
using vsql::preview_storage::Space;

static constexpr const char kIscVec[] = "ISC_VEC";
static constexpr const char kIscDistance[] = "isc_distance";
static constexpr const char kIscHelper[] = "isc_helper";
static constexpr const char kIscIndex[] = "isc_index";
static constexpr const char kIscProfile[] = "isc_profile";

static void vec_from_string(std::string_view /*from*/, vsql::CustomResult out) {
  auto buf = out.buffer();
  memset(buf.data(), 0, buf.size());
  out.set_length(buf.size());
}

static void vec_to_string(vsql::CustomArg /*in*/, vsql::StringResult out) {
  out.set(std::string_view("[0,0,0,0]"));
}

static int vec_compare(vsql::CustomArg /*a*/, vsql::CustomArg /*b*/) {
  return 0;
}

constexpr auto ISC_VEC = vsql::make_type<kIscVec>()
                             .persisted_length(16)
                             .max_decode_buffer_length(256)
                             .from_string<&vec_from_string>()
                             .to_string<&vec_to_string>()
                             .compare<&vec_compare>()
                             .intrinsic_default_str("[0,0,0,0]")
                             .build();

static void isc_distance_impl(vsql::CustomArg /*a*/, vsql::CustomArg /*b*/,
                              vsql::RealResult out) {
  out.set(0.0);
}

static constexpr auto ISC_DISTANCE_FN =
    vsql::make_func<&isc_distance_impl>(kIscDistance)
        .returns(vsql::REAL)
        .param(ISC_VEC)
        .param(ISC_VEC)
        .deterministic()
        .build();

static void isc_helper_impl(vsql::CustomArg /*a*/, vsql::RealResult out) {
  out.set(0.0);
}

static constexpr auto ISC_HELPER_FN =
    make_index_function<&isc_helper_impl>(kIscHelper)
        .returns(vsql::REAL)
        .param(ISC_VEC)
        .deterministic()
        .build();

static bool isc_create(ibc::Ctx *ctx, const Index & /*index*/,
                       Space::Ref space_ref, Segment::TrxRef trx_ref, char *err,
                       uint32_t err_len) {
  Segment::PageRef root = 0;
  if (ctx->storage().create_segment(space_ref, 1, trx_ref, root) !=
      Error::SUCCESS) {
    const std::string_view msg = vsql::preview_storage::last_error();
    snprintf(err, err_len, "isc_index create: %.*s",
             static_cast<int>(msg.size()), msg.data());
    return true;
  }
  return false;
}

// clang-format off
static constexpr auto ISC_INDEX =
    make_index_type<kIscIndex, ibc::DupCtx>()
        .lifecycle()
            .create<&isc_create>()
            .load<&ibc::dup_load>()
            .drop<&ibc::dup_drop>()
        .dml()
            .insert<&ibc::dup_insert>()
            .mark_delete<&ibc::dup_mark_delete>()
            .purge<&ibc::dup_purge>()
        .scan()
            .begin<&ibc::dup_begin>()
            .position<&ibc::dup_position>()
            .fetch<&ibc::dup_fetch>()
            .validate<&ibc::dup_validate>()
            .save<&ibc::dup_save>()
            .restore<&ibc::dup_restore>()
            .end<&ibc::dup_end>()
        .global()
            .capabilities(Index::Support::KNN)
            .storage_props(Index::Storage::HAS_ROW_REF)
        .build();
// clang-format on

static const auto ISC_PROFILE =
    make_index_profile(kIscProfile)
        .for_type(kIscVec)
        .using_index(kIscIndex)
        .with_function<ISC_DISTANCE_FN>(1, FunctionKind::Order)
        .with_helper<ISC_HELPER_FN>(1)
        .ordering(Index::Ordering::ASC)
        .default_for_type(true)
        .build();

static auto INDEX_TYPE = IndexTypeCapability().index_type(ISC_INDEX);
static auto INDEX_PROFILE = IndexProfileCapability().index_profile(ISC_PROFILE);

VEF_GENERATE_ENTRY_POINTS(vsql::make_extension()
                              .func(ISC_DISTANCE_FN)
                              .with(INDEX_TYPE)
                              .with(INDEX_PROFILE)
                              .type(ISC_VEC))
