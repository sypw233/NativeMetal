// SPDX-License-Identifier: BSD-2-Clause-Patent
// Offline ASan/UBSan unit tests for air_metadata.cpp parse_struct_type_info().
#include "air_to_nir/bitcode_reader.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace nm::air;

namespace {

struct MdBuilder {
    AirModule mod;
    uint32_t u32_tid = 0;

    MdBuilder() {
        // Metadata ID 0 is reserved as null.
        mod.metadata.push_back(AirMetadata{});
        AirType u32;
        u32.kind = TypeKind::Integer;
        u32.bit_width = 32;
        u32_tid = static_cast<uint32_t>(mod.types.size());
        mod.types.push_back(u32);
    }

    uint32_t md_str(const std::string &s) {
        AirMetadata m;
        m.kind = MdKind::String;
        m.str = s;
        const uint32_t id = static_cast<uint32_t>(mod.metadata.size());
        mod.metadata.push_back(std::move(m));
        return id;
    }

    uint32_t md_u32(uint64_t val) {
        AirConstant c;
        c.kind = ValueKind::ConstInt;
        c.type_id = u32_tid;
        c.int_val = val;
        const uint32_t cidx = static_cast<uint32_t>(mod.constants.size());
        mod.constants.push_back(std::move(c));
        const uint32_t vid = static_cast<uint32_t>(mod.values.size());
        mod.values.push_back(AirValueRef{ValueKind::ConstInt, u32_tid, cidx});

        AirMetadata m;
        m.kind = MdKind::Value;
        m.val_type_id = u32_tid;
        m.val_id = vid;
        const uint32_t id = static_cast<uint32_t>(mod.metadata.size());
        mod.metadata.push_back(std::move(m));
        return id;
    }

    uint32_t md_node(std::vector<uint32_t> ops) {
        AirMetadata m;
        m.kind = MdKind::Node;
        m.operands = std::move(ops);
        const uint32_t id = static_cast<uint32_t>(mod.metadata.size());
        mod.metadata.push_back(std::move(m));
        return id;
    }

    uint32_t md_fn(const std::string &name) {
        AirFunction fn;
        fn.name = name;
        const uint32_t fidx = static_cast<uint32_t>(mod.functions.size());
        mod.functions.push_back(std::move(fn));
        const uint32_t vid = static_cast<uint32_t>(mod.values.size());
        mod.values.push_back(AirValueRef{ValueKind::Function, 0, fidx});

        AirMetadata m;
        m.kind = MdKind::Value;
        m.val_id = vid;
        const uint32_t id = static_cast<uint32_t>(mod.metadata.size());
        mod.metadata.push_back(std::move(m));
        return id;
    }

    uint32_t md_indirect_arg_buf(uint32_t loc_idx, uint32_t byte_size) {
        return md_node({
            md_u32(0),
            md_str("air.buffer"),
            md_str("air.location_index"), md_u32(loc_idx),
            md_str("air.buffer_size"), md_u32(byte_size),
        });
    }

    const std::vector<AirArgBufField> &parse_argbuf_fields(uint32_t root_sti) {
        const uint32_t arg0 = md_node({
            md_u32(0),
            md_str("air.indirect_buffer"),
            md_str("air.location_index"), md_u32(0),
            md_str("air.struct_type_info"), root_sti,
        });
        const uint32_t args_node = md_node({arg0});
        const uint32_t entry_node = md_node({md_fn("entry"), md_node({}), args_node});
        mod.named_metadata["air.kernel"].push_back(entry_node);

        std::string err;
        if (!parse_air_metadata(mod, err)) {
            std::fprintf(stderr, "[FAIL] parse_air_metadata failed: %s\n", err.c_str());
            std::exit(1);
        }
        if (mod.entries.size() != 1u || mod.entries[0].inputs.size() != 1u) {
            std::fprintf(stderr, "[FAIL] unexpected entry/arg count\n");
            std::exit(1);
        }
        return mod.entries[0].inputs[0].argbuf_fields;
    }
};

void require(bool cond, const char *msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s\n", msg);
        std::exit(1);
    }
}

void test_prefix_nested() {
    MdBuilder b;
    const uint32_t sub_a = b.md_node({
        b.md_u32(0), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("x"),
        b.md_u32(4), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("y"),
    });
    const uint32_t sub_b = b.md_node({
        b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device float*"), b.md_str("ptr"),
        b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(2, 16),
    });
    // Prefix struct followed by another prefix struct followed by a scalar tail.
    const uint32_t root = b.md_node({
        b.md_str("air.struct_type_info"), sub_a,
        b.md_u32(16), b.md_u32(8), b.md_u32(0), b.md_str("struct.InnerA"), b.md_str("inner_a"),
        b.md_str("air.struct_type_info"), sub_b,
        b.md_u32(32), b.md_u32(8), b.md_u32(0), b.md_str("struct.InnerB"), b.md_str("inner_b"),
        b.md_u32(48), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("tail"),
    });
    const auto &fields = b.parse_argbuf_fields(root);
    require(fields.size() == 4u, "prefix nested: expected 4 flattened fields");
    require(fields[0].field_name == "x" && fields[0].byte_offset == 16u, "prefix nested: x offset");
    require(fields[1].field_name == "y" && fields[1].byte_offset == 20u, "prefix nested: y offset");
    require(fields[2].field_name == "ptr" && fields[2].byte_offset == 32u &&
                fields[2].location_index == 2u,
            "prefix nested: ptr offset/location");
    require(fields[3].field_name == "tail" && fields[3].byte_offset == 48u &&
                fields[3].type_name == "float",
            "prefix nested: tail offset/type");
    std::printf("[PASS] air_metadata prefix nested\n");
}

void test_non_trailing_suffix_nested() {
    MdBuilder b;
    const uint32_t sub = b.md_node({
        b.md_u32(0), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("sx"),
        b.md_u32(4), b.md_u32(4), b.md_u32(0), b.md_str("uint"), b.md_str("sy"),
    });
    // Suffix form followed by a non-struct tail field: must NOT be misclassified as tail's prefix.
    const uint32_t root = b.md_node({
        b.md_u32(16), b.md_u32(8), b.md_u32(0), b.md_str("struct.Inner"), b.md_str("inner"),
        b.md_str("air.struct_type_info"), sub,
        b.md_u32(32), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("tail"),
    });
    const auto &fields = b.parse_argbuf_fields(root);
    require(fields.size() == 3u, "non-trailing suffix: expected 3 fields");
    require(fields[0].field_name == "sx" && fields[0].byte_offset == 16u,
            "non-trailing suffix: sx offset");
    require(fields[1].field_name == "sy" && fields[1].byte_offset == 20u,
            "non-trailing suffix: sy offset");
    require(fields[2].field_name == "tail" && fields[2].byte_offset == 32u &&
                fields[2].type_name == "float",
            "non-trailing suffix: tail preserved");
    std::printf("[PASS] air_metadata non-trailing suffix nested\n");
}

void test_trailing_suffix_nested() {
    MdBuilder b;
    const uint32_t sub = b.md_node({
        b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device uint*"), b.md_str("buf"),
        b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(1, 32),
    });
    // Non-struct head followed by a trailing suffix-nested struct.
    const uint32_t root = b.md_node({
        b.md_u32(0), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("head"),
        b.md_u32(8), b.md_u32(8), b.md_u32(0), b.md_str("struct.Inner"), b.md_str("inner"),
        b.md_str("air.struct_type_info"), sub,
    });
    const auto &fields = b.parse_argbuf_fields(root);
    require(fields.size() == 2u, "trailing suffix: expected 2 fields");
    require(fields[0].field_name == "head" && fields[0].byte_offset == 0u,
            "trailing suffix: head offset");
    require(fields[1].field_name == "buf" && fields[1].byte_offset == 8u &&
                fields[1].location_index == 1u,
            "trailing suffix: buf offset/location");
    std::printf("[PASS] air_metadata trailing suffix nested\n");
}

void test_base_location_accumulation() {
    // Part A: suffix nested with air.indirect_argument(first_location=5) BEFORE suffix tag.
    {
        MdBuilder b;
        const uint32_t sub = b.md_node({
            b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device float*"), b.md_str("leaf"),
            b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(2, 16),
        });
        const uint32_t root = b.md_node({
            b.md_u32(16), b.md_u32(8), b.md_u32(0), b.md_str("struct.Inner"), b.md_str("inner"),
            b.md_str("air.indirect_argument"), b.md_u32(5),
            b.md_str("air.struct_type_info"), sub,
            b.md_u32(32), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("tail"),
        });
        const auto &fields = b.parse_argbuf_fields(root);
        require(fields.size() == 2u, "base_location suffix-after-arg: expected 2 fields");
        require(fields[0].field_name == "leaf" && fields[0].byte_offset == 16u &&
                    fields[0].location_index == 7u,
                "base_location suffix-after-arg: expected location 5+2=7");
        require(fields[1].field_name == "tail" && fields[1].byte_offset == 32u,
                "base_location suffix-after-arg: tail preserved");
    }
    // Part B: suffix nested with air.indirect_argument(first_location=10) AFTER suffix tag.
    {
        MdBuilder b;
        const uint32_t sub = b.md_node({
            b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device float*"), b.md_str("leaf"),
            b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(3, 16),
        });
        const uint32_t root = b.md_node({
            b.md_u32(8), b.md_u32(8), b.md_u32(0), b.md_str("struct.Inner"), b.md_str("inner"),
            b.md_str("air.struct_type_info"), sub,
            b.md_str("air.indirect_argument"), b.md_u32(10),
        });
        const auto &fields = b.parse_argbuf_fields(root);
        require(fields.size() == 1u, "base_location arg-after-suffix: expected 1 field");
        require(fields[0].field_name == "leaf" && fields[0].byte_offset == 8u &&
                    fields[0].location_index == 13u,
                "base_location arg-after-suffix: expected location 10+3=13");
    }
    // Part C: prefix nested with two levels of base_location accumulation (4 + 3 + 2 = 9).
    {
        MdBuilder b;
        const uint32_t inner = b.md_node({
            b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device float*"), b.md_str("deep"),
            b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(2, 16),
        });
        const uint32_t mid = b.md_node({
            b.md_str("air.struct_type_info"), inner,
            b.md_u32(8), b.md_u32(8), b.md_u32(0), b.md_str("struct.Inner"), b.md_str("in"),
            b.md_str("air.indirect_argument"), b.md_u32(3),
        });
        const uint32_t root = b.md_node({
            b.md_str("air.struct_type_info"), mid,
            b.md_u32(16), b.md_u32(16), b.md_u32(0), b.md_str("struct.Mid"), b.md_str("mid"),
            b.md_str("air.indirect_argument"), b.md_u32(4),
        });
        const auto &fields = b.parse_argbuf_fields(root);
        require(fields.size() == 1u, "base_location prefix 2-level: expected 1 field");
        require(fields[0].field_name == "deep" && fields[0].byte_offset == 24u &&
                    fields[0].location_index == 9u,
                "base_location prefix 2-level: expected offset 24 and location 4+3+2=9");
    }
    // Part D: non-struct field followed by a prefix-nested struct field.
    {
        MdBuilder b;
        const uint32_t sub = b.md_node({
            b.md_u32(0), b.md_u32(8), b.md_u32(0), b.md_str("device float*"), b.md_str("sub_buf"),
            b.md_str("air.indirect_argument"), b.md_indirect_arg_buf(1, 8),
        });
        const uint32_t root = b.md_node({
            b.md_u32(0), b.md_u32(4), b.md_u32(0), b.md_str("float"), b.md_str("head"),
            b.md_str("air.struct_type_info"), sub,
            b.md_u32(8), b.md_u32(8), b.md_u32(0), b.md_str("struct.Sub"), b.md_str("sub"),
            b.md_str("air.indirect_argument"), b.md_u32(6),
        });
        const auto &fields = b.parse_argbuf_fields(root);
        require(fields.size() == 2u, "float-then-prefix-struct: expected 2 fields");
        require(fields[0].field_name == "head" && fields[0].byte_offset == 0u,
                "float-then-prefix-struct: head offset");
        require(fields[1].field_name == "sub_buf" && fields[1].byte_offset == 8u &&
                    fields[1].location_index == 7u,
                "float-then-prefix-struct: expected location 6+1=7");
    }
    std::printf("[PASS] air_metadata base_location accumulation\n");
}

} // namespace

int main() {
    test_prefix_nested();
    test_non_trailing_suffix_nested();
    test_trailing_suffix_nested();
    test_base_location_accumulation();
    std::printf("PASS: air_metadata_test (4/4 scenarios)\n");
    return 0;
}
