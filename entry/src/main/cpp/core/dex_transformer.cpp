#include "dex_transformer.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <tuple>
#include <unordered_map>
#include <mbedtls/sha1.h>
#include <zlib.h>
#include "slicer/reader.h"
#include "slicer/writer.h"
#include "slicer/code_ir.h"
#include "slicer/dex_ir_builder.h"
#include "slicer/instrumentation.h"

namespace dock {
namespace {
uint32_t leb(const Bytes& b, size_t& p) {
    uint32_t n = 0;
    for (int i = 0; i < 5; ++i) { require(p < b.size(), "DEX", "truncated ULEB128"); uint8_t v = b[p++]; require(i != 4 || (v & 0xf0) == 0, "DEX", "ULEB128 overflow"); n |= uint32_t(v & 127) << (7 * i); if (!(v & 128)) return n; }
    throw Error("DEX", 20001, "unterminated ULEB128");
}
int32_t sleb(const Bytes& b, size_t& p) {
    uint32_t n = 0; int shift = 0; uint8_t v = 0;
    for (int i = 0; i < 5; ++i) { require(p < b.size(), "DEX", "truncated SLEB128"); v = b[p++]; n |= uint32_t(v & 127) << shift; shift += 7; if (!(v & 128)) { if (shift < 32 && (v & 64)) n |= UINT32_MAX << shift; return static_cast<int32_t>(n); } }
    throw Error("DEX", 20001, "unterminated SLEB128");
}
struct ClassMeta { std::string descriptor, super; uint32_t flags; size_t dexIndex; };
class DexView {
    const Bytes& b_;
    std::set<uint32_t> checkedCode_, checkedSets_, checkedAnnotations_, checkedDirectories_;
    size_t valueBudget_ = 0;
    void range(uint64_t p, uint64_t n) const { require(p <= b_.size() && n <= b_.size() - p, "DEX", "DEX offset/length out of bounds"); }
    void typeList(uint32_t p) {
        if (p == 0) return; range(p, 4); uint32_t n = u32(b_, p); require(n <= 65535, "DEX", "too many type-list entries"); range(uint64_t(p) + 4, uint64_t(n) * 2);
        for (uint32_t i = 0; i < n; ++i) require(u16(b_, p + 4 + size_t(i) * 2) < types.size(), "DEX", "type-list index out of bounds");
    }
    void encodedValue(size_t& p, int depth) {
        require(depth < 128 && ++valueBudget_ < 2000000 && p < b_.size(), "DEX", "encoded value depth/budget exceeded"); uint8_t h = b_[p++], type = h & 31, arg = h >> 5;
        if (type == 0x1c) { require(arg == 0, "DEX", "invalid array value header"); uint32_t count = leb(b_, p); require(count < 1000000, "DEX", "encoded array too large"); while (count--) encodedValue(p, depth + 1); return; }
        if (type == 0x1d) { require(arg == 0, "DEX", "invalid annotation header"); annotationBody(p, depth + 1); return; }
        if (type == 0x1e || type == 0x1f) { require((type == 0x1e && arg == 0) || (type == 0x1f && arg <= 1), "DEX", "invalid null/boolean value"); return; }
        size_t n = arg + 1; range(p, n); uint64_t value = 0; for (size_t i = 0; i < n; ++i) value |= uint64_t(b_[p + i]) << (8 * i); p += n;
        switch (type) {
            case 0: require(arg == 0, "DEX", "invalid byte value"); break;
            case 2: case 3: require(arg <= 1, "DEX", "invalid short value"); break;
            case 4: case 0x10: require(arg <= 3, "DEX", "invalid int/float value"); break;
            case 6: case 0x11: require(arg <= 7, "DEX", "invalid wide value"); break;
            case 0x17: require(arg <= 3 && value < strings.size(), "DEX", "encoded string index invalid"); break;
            case 0x18: require(arg <= 3 && value < types.size(), "DEX", "encoded type index invalid"); break;
            case 0x19: case 0x1b: require(arg <= 3 && value < u32(b_, 80), "DEX", "encoded field index invalid"); break;
            case 0x1a: require(arg <= 3 && value < u32(b_, 88), "DEX", "encoded method index invalid"); break;
            case 0x15: require(arg <= 3 && value < u32(b_, 72), "DEX", "encoded prototype index invalid"); break;
            case 0x16: require(arg <= 3, "DEX", "encoded method handle invalid"); break;
            default: throw Error("DEX", 20001, "unsupported encoded value type");
        }
    }
    void annotationBody(size_t& p, int depth) {
        require(leb(b_, p) < types.size(), "DEX", "annotation type out of bounds"); uint32_t count = leb(b_, p); require(count <= strings.size(), "DEX", "annotation element count out of bounds");
        for (uint32_t i = 0; i < count; ++i) { require(leb(b_, p) < strings.size(), "DEX", "annotation name out of bounds"); encodedValue(p, depth); }
    }
    void annotationSet(uint32_t p) {
        if (!p || !checkedSets_.insert(p).second) return; range(p, 4); uint32_t count = u32(b_, p); range(uint64_t(p) + 4, uint64_t(count) * 4);
        for (uint32_t i = 0; i < count; ++i) { uint32_t off = u32(b_, p + 4 + size_t(i) * 4); range(off, 1); if (checkedAnnotations_.insert(off).second) { require(b_[off] <= 2, "DEX", "invalid annotation visibility"); size_t cursor = off + 1; annotationBody(cursor, 0); } }
    }
    void directory(uint32_t p) {
        if (!p || !checkedDirectories_.insert(p).second) return; range(p, 16); annotationSet(u32(b_, p)); uint32_t fields = u32(b_, p + 4), methods = u32(b_, p + 8), parameters = u32(b_, p + 12);
        range(uint64_t(p) + 16, (uint64_t(fields) + methods + parameters) * 8); size_t cursor = p + 16;
        for (uint32_t i = 0; i < fields + methods; ++i, cursor += 8) { require(u32(b_, cursor) < (i < fields ? u32(b_, 80) : u32(b_, 88)), "DEX", "annotation member index invalid"); annotationSet(u32(b_, cursor + 4)); }
        for (uint32_t i = 0; i < parameters; ++i, cursor += 8) { require(u32(b_, cursor) < u32(b_, 88), "DEX", "parameter annotation member invalid"); uint32_t off = u32(b_, cursor + 4); range(off, 4); uint32_t count = u32(b_, off); range(uint64_t(off) + 4, uint64_t(count) * 4); for (uint32_t k = 0; k < count; ++k) annotationSet(u32(b_, off + 4 + size_t(k) * 4)); }
    }
    void debug(uint32_t p, uint16_t registers) {
        if (!p) return; size_t cursor = p; (void)leb(b_, cursor); uint32_t params = leb(b_, cursor); require(params <= registers, "DEX", "debug parameter count invalid");
        for (uint32_t i = 0; i < params; ++i) require(leb(b_, cursor) <= strings.size(), "DEX", "debug parameter name invalid");
        uint64_t pc = 0;
        for (size_t budget = 0; budget < b_.size(); ++budget) {
            range(cursor, 1); uint8_t op = b_[cursor++];
            if (op == 0) return;
            if (op == 1) pc += leb(b_, cursor);
            else if (op == 2) (void)sleb(b_, cursor);
            else if (op == 3 || op == 4) { require(leb(b_, cursor) < registers && leb(b_, cursor) <= strings.size() && leb(b_, cursor) <= types.size(), "DEX", "debug local invalid"); if (op == 4) require(leb(b_, cursor) <= strings.size(), "DEX", "debug signature invalid"); }
            else if (op == 5 || op == 6) require(leb(b_, cursor) < registers, "DEX", "debug register invalid");
            else if (op == 9) require(leb(b_, cursor) <= strings.size(), "DEX", "debug source file invalid");
            else if (op >= 10) pc += (op - 10) / 15;
            // R8 shares PC-based debug streams between differently sized methods.
            // Debug PCs are metadata, not branch targets; still bound the stream
            // and its arithmetic before handing it to slicer.
            require(pc <= UINT32_MAX, "DEX", "debug program address overflow");
        }
        throw Error("DEX", 20001, "unterminated debug program");
    }
    void code(uint32_t p) {
        if (!p || !checkedCode_.insert(p).second) return; require(p % 4 == 0, "DEX", "code_item must be aligned"); range(p, 16); uint16_t regs = u16(b_, p), ins = u16(b_, p + 2), tries = u16(b_, p + 6); uint32_t count = u32(b_, p + 12);
        require(regs >= ins && count > 0, "DEX", "invalid code register/instruction count"); range(uint64_t(p) + 16, uint64_t(count) * 2); size_t begin = p + 16;
        for (uint32_t pc = 0; pc < count;) {
            uint16_t first = u16(b_, begin + size_t(pc) * 2); uint64_t width = 0;
            if ((first & 255) == 0 && first != 0) {
                require((pc & 1) == 0 && count - pc >= 2, "DEX", "unaligned/truncated instruction payload");
                if (first == 0x100) width = 4 + uint64_t(u16(b_, begin + size_t(pc + 1) * 2)) * 2;
                else if (first == 0x200) width = 2 + uint64_t(u16(b_, begin + size_t(pc + 1) * 2)) * 4;
                else if (first == 0x300) { require(count - pc >= 4, "DEX", "truncated array payload"); uint16_t size = u16(b_, begin + size_t(pc + 1) * 2); require(size == 1 || size == 2 || size == 4 || size == 8, "DEX", "invalid array element width"); width = 4 + (uint64_t(size) * u32(b_, begin + size_t(pc + 2) * 2) + 1) / 2; }
                else throw Error("DEX", 20001, "unknown DEX payload");
            } else width = dex::GetWidthFromBytecode(reinterpret_cast<const dex::u2*>(b_.data() + begin + size_t(pc) * 2));
            require(width > 0 && width <= count - pc, "DEX", "truncated or unsupported Dalvik instruction"); pc += static_cast<uint32_t>(width);
        }
        debug(u32(b_, p + 8), regs);
        if (tries != 0) {
            size_t end = begin + size_t(count) * 2; if (count & 1) end += 2; range(end, size_t(tries) * 8); size_t handlers = end + size_t(tries) * 8, cursor = handlers; uint32_t handlerCount = leb(b_, cursor); require(handlerCount <= count, "DEX", "catch handler count invalid"); std::set<size_t> offsets;
            for (uint32_t i = 0; i < handlerCount; ++i) { offsets.insert(cursor - handlers); int32_t n = sleb(b_, cursor); require(n != INT32_MIN && uint64_t(n < 0 ? -int64_t(n) : n) <= count, "DEX", "catch handler size invalid"); for (int64_t j = 0; j < (n < 0 ? -int64_t(n) : n); ++j) require(leb(b_, cursor) < types.size() && leb(b_, cursor) < count, "DEX", "catch type/address invalid"); if (n <= 0) require(leb(b_, cursor) < count, "DEX", "catch-all address invalid"); }
            for (uint16_t i = 0; i < tries; ++i) { size_t t = end + size_t(i) * 8; require(uint64_t(u32(b_, t)) + u16(b_, t + 4) <= count && offsets.count(u16(b_, t + 6)), "DEX", "try region or catch offset invalid"); }
        }
    }
public:
    std::vector<std::string> strings, types;
    std::vector<ClassMeta> classes;
    explicit DexView(const Bytes& bytes, size_t index = 0) : b_(bytes) {
        require(b_.size() >= 112 && std::memcmp(b_.data(), "dex\n", 4) == 0 && b_[7] == 0 && std::memcmp(b_.data() + 4, "035", 3) >= 0 && std::memcmp(b_.data() + 4, "040", 3) <= 0, "DEX", "standard DEX 035..040 required");
        require(u32(b_, 32) == b_.size() && u32(b_, 36) == 112 && u32(b_, 40) == 0x12345678, "DEX", "DEX file/header/endian mismatch");
        Bytes signature(20); require(mbedtls_sha1(b_.data() + 32, b_.size() - 32, signature.data()) == 0 && std::equal(signature.begin(), signature.end(), b_.begin() + 12) && u32(b_, 8) == ::adler32(::adler32(0, Z_NULL, 0), b_.data() + 12, b_.size() - 12), "DEX", "DEX SHA-1/Adler32 mismatch");
        for (const auto& item : std::vector<std::pair<size_t,size_t>>{{56,4},{64,4},{72,12},{80,8},{88,8},{96,32}}) { uint32_t n = u32(b_, item.first), off = u32(b_, item.first + 4); require(n <= 1000000 && (n == 0 || off % 4 == 0), "DEX", "invalid DEX index table"); range(off, uint64_t(n) * item.second); }
        require(u32(b_, 64) <= 65535 && u32(b_, 72) <= 65535 && u32(b_, 80) <= 65535 && u32(b_, 88) <= 65535, "DEX", "DEX 64K index limit exceeded");
        range(u32(b_, 108), u32(b_, 104)); require(uint64_t(u32(b_, 108)) + u32(b_, 104) == b_.size(), "DEX", "DEX data section mismatch"); uint32_t map = u32(b_, 52); range(map, 4); uint32_t mapCount = u32(b_, map); require(mapCount <= 128, "DEX", "invalid DEX map"); range(uint64_t(map) + 4, uint64_t(mapCount) * 12);
        for (uint32_t i = 0; i < u32(b_, 56); ++i) { size_t p = u32(b_, u32(b_, 60) + size_t(i) * 4); (void)leb(b_, p); auto end = std::find(b_.begin() + p, b_.end(), uint8_t(0)); require(end != b_.end(), "DEX", "unterminated DEX string"); strings.emplace_back(b_.begin() + p, end); }
        for (uint32_t i = 0; i < u32(b_, 64); ++i) { uint32_t string = u32(b_, u32(b_, 68) + size_t(i) * 4); require(string < strings.size(), "DEX", "type string index out of bounds"); types.push_back(strings[string]); }
        for (uint32_t i = 0; i < u32(b_, 72); ++i) { size_t p = u32(b_, 76) + size_t(i) * 12; require(u32(b_, p) < strings.size() && u32(b_, p + 4) < types.size(), "DEX", "prototype index out of bounds"); typeList(u32(b_, p + 8)); }
        for (uint32_t i = 0; i < u32(b_, 80); ++i) { size_t p = u32(b_, 84) + size_t(i) * 8; require(u16(b_, p) < types.size() && u16(b_, p + 2) < types.size() && u32(b_, p + 4) < strings.size(), "DEX", "field index out of bounds"); }
        for (uint32_t i = 0; i < u32(b_, 88); ++i) { size_t p = u32(b_, 92) + size_t(i) * 8; require(u16(b_, p) < types.size() && u16(b_, p + 2) < u32(b_, 72) && u32(b_, p + 4) < strings.size(), "DEX", "method index out of bounds"); }
        for (uint32_t i = 0; i < u32(b_, 96); ++i) {
            size_t p = u32(b_, 100) + size_t(i) * 32; uint32_t type = u32(b_, p), super = u32(b_, p + 8), file = u32(b_, p + 16); require(type < types.size() && (super == UINT32_MAX || super < types.size()) && (file == UINT32_MAX || file < strings.size()), "DEX", "class definition index invalid");
            require(!types[type].empty() && types[type][0] == 'L' && types[type].back() == ';', "DEX", "invalid class descriptor"); classes.push_back(ClassMeta{types[type], super == UINT32_MAX ? std::string{} : types[super], u32(b_, p + 4), index}); typeList(u32(b_, p + 12)); directory(u32(b_, p + 20));
            if (uint32_t data = u32(b_, p + 24)) {
                size_t cursor = data; uint32_t sf = leb(b_, cursor), inf = leb(b_, cursor), dm = leb(b_, cursor), vm = leb(b_, cursor); require(uint64_t(sf) + inf <= u32(b_, 80) && uint64_t(dm) + vm <= u32(b_, 88), "DEX", "class data count invalid");
                for (uint32_t count : {sf, inf}) { uint64_t idx = 0; for (uint32_t k = 0; k < count; ++k) { idx += leb(b_, cursor); require(idx < u32(b_, 80), "DEX", "encoded field index invalid"); (void)leb(b_, cursor); } }
                std::set<uint32_t> seen;
                for (uint32_t count : {dm, vm}) { uint64_t idx = 0; for (uint32_t k = 0; k < count; ++k) { idx += leb(b_, cursor); require(idx < u32(b_, 88) && seen.insert(idx).second, "DEX", "duplicate/invalid encoded method"); (void)leb(b_, cursor); code(leb(b_, cursor)); } }
            }
            if (uint32_t init = u32(b_, p + 28)) { size_t cursor = init; uint32_t count = leb(b_, cursor); require(count <= u32(b_, 80), "DEX", "static value count invalid"); while (count--) encodedValue(cursor, 0); }
        }
    }
};
class HelperImporter {
    std::shared_ptr<ir::DexFile> source_, target_;
    ir::Builder builder_;
    std::unordered_map<const ir::Node*, ir::Node*> nodes_;
    template<class T, class F> T* clone(T* old, F create) { if (!old) return nullptr; auto i = nodes_.find(old); if (i != nodes_.end()) return static_cast<T*>(i->second); T* fresh = create(); nodes_.emplace(old, fresh); return fresh; }
    ir::String* string(ir::String* p) { return clone(p, [&] { return builder_.GetAsciiString(p->c_str()); }); }
    ir::Type* type(ir::Type* p) { return clone(p, [&] { return builder_.GetType(string(p->descriptor)); }); }
    ir::TypeList* typeList(ir::TypeList* p) { return clone(p, [&] { std::vector<ir::Type*> v; for (auto t : p->types) v.push_back(type(t)); return builder_.GetTypeList(v); }); }
    ir::Proto* proto(ir::Proto* p) { return clone(p, [&] { return builder_.GetProto(type(p->return_type), typeList(p->param_types)); }); }
    ir::FieldDecl* field(ir::FieldDecl* p) { return clone(p, [&] { return builder_.GetFieldDecl(string(p->name), type(p->type), type(p->parent)); }); }
    ir::MethodDecl* method(ir::MethodDecl* p) { return clone(p, [&] { return builder_.GetMethodDecl(string(p->name), proto(p->prototype), type(p->parent)); }); }
    ir::EncodedValue* value(ir::EncodedValue* p) {
        return clone(p, [&] { auto q = target_->Alloc<ir::EncodedValue>(); q->type = p->type; std::memcpy(&q->u, &p->u, sizeof(q->u)); switch (p->type) { case 0x17: q->u.string_value = string(p->u.string_value); break; case 0x18: q->u.type_value = type(p->u.type_value); break; case 0x19: q->u.field_value = field(p->u.field_value); break; case 0x1a: q->u.method_value = method(p->u.method_value); break; case 0x1b: q->u.enum_value = field(p->u.enum_value); break; case 0x1c: q->u.array_value = array(p->u.array_value); break; case 0x1d: q->u.annotation_value = annotation(p->u.annotation_value); break; default: break; } return q; });
    }
    ir::EncodedArray* array(ir::EncodedArray* p) { return clone(p, [&] { auto q = target_->Alloc<ir::EncodedArray>(); for (auto v : p->values) q->values.push_back(value(v)); return q; }); }
    ir::Annotation* annotation(ir::Annotation* p) { return clone(p, [&] { auto q = target_->Alloc<ir::Annotation>(); q->type = type(p->type); q->visibility = p->visibility; for (auto e : p->elements) { auto n = target_->Alloc<ir::AnnotationElement>(); n->name = string(e->name); n->value = value(e->value); q->elements.push_back(n); } return q; }); }
    ir::AnnotationSet* annotationSet(ir::AnnotationSet* p) { return clone(p, [&] { auto q = target_->Alloc<ir::AnnotationSet>(); for (auto a : p->annotations) q->annotations.push_back(annotation(a)); return q; }); }
    ir::AnnotationsDirectory* directory(ir::AnnotationsDirectory* p) {
        return clone(p, [&] { auto q = target_->Alloc<ir::AnnotationsDirectory>(); q->class_annotation = annotationSet(p->class_annotation);
            for (auto a : p->field_annotations) { auto n = target_->Alloc<ir::FieldAnnotation>(); n->field_decl = field(a->field_decl); n->annotations = annotationSet(a->annotations); q->field_annotations.push_back(n); }
            for (auto a : p->method_annotations) { auto n = target_->Alloc<ir::MethodAnnotation>(); n->method_decl = method(a->method_decl); n->annotations = annotationSet(a->annotations); q->method_annotations.push_back(n); }
            for (auto a : p->param_annotations) { auto n = target_->Alloc<ir::ParamAnnotation>(); n->method_decl = method(a->method_decl); n->annotations = target_->Alloc<ir::AnnotationSetRefList>(); for (auto s : a->annotations->annotations) n->annotations->annotations.push_back(annotationSet(s)); q->param_annotations.push_back(n); } return q; });
    }
    void operand(lir::Operand* p) {
        if (auto x = dynamic_cast<lir::String*>(p)) { x->ir_string = string(x->ir_string); x->index = x->ir_string->orig_index; }
        else if (auto x = dynamic_cast<lir::Type*>(p)) { x->ir_type = type(x->ir_type); x->index = x->ir_type->orig_index; }
        else if (auto x = dynamic_cast<lir::Field*>(p)) { x->ir_field = field(x->ir_field); x->index = x->ir_field->orig_index; }
        else if (auto x = dynamic_cast<lir::Method*>(p)) { x->ir_method = method(x->ir_method); x->index = x->ir_method->orig_index; }
        else if (auto x = dynamic_cast<lir::Proto*>(p)) { x->ir_proto = proto(x->ir_proto); x->index = x->ir_proto->orig_index; }
        else require(dynamic_cast<lir::MethodHandle*>(p) == nullptr, "DEX", "helper method handles unsupported");
    }
    ir::EncodedMethod* encodedMethod(ir::EncodedMethod* p) {
        auto q = target_->Alloc<ir::EncodedMethod>(); q->decl = method(p->decl); q->access_flags = p->access_flags;
        if (p->code) {
            q->code = target_->Alloc<ir::Code>(); q->code->registers = p->code->registers; q->code->ins_count = p->code->ins_count; q->code->outs_count = p->code->outs_count;
            if (p->code->debug_info) { q->code->debug_info = target_->Alloc<ir::DebugInfo>(); q->code->debug_info->line_start = p->code->debug_info->line_start; }
            lir::CodeIr code(p, source_); code.ir_method = q; code.dex_ir = target_;
            for (auto instruction : code.instructions) {
                if (auto bytecode = dynamic_cast<lir::Bytecode*>(instruction)) for (auto o : bytecode->operands) operand(o);
                else if (auto debug = dynamic_cast<lir::DbgInfoAnnotation*>(instruction)) for (auto o : debug->operands) operand(o);
                else if (auto header = dynamic_cast<lir::DbgInfoHeader*>(instruction)) for (auto& name : header->param_names) name = string(name);
                else if (auto end = dynamic_cast<lir::TryBlockEnd*>(instruction)) for (auto& handler : end->handlers) handler.ir_type = type(handler.ir_type);
            }
            code.Assemble();
        }
        return q;
    }
public:
    HelperImporter(std::shared_ptr<ir::DexFile> source, std::shared_ptr<ir::DexFile> target) : source_(std::move(source)), target_(std::move(target)), builder_(target_) {}
    void import() {
        for (const auto& p : source_->classes) {
            auto q = target_->Alloc<ir::Class>(); q->type = type(p->type); require(q->type->class_def == nullptr, "DEX", "helper class already exists"); q->type->class_def = q; q->orig_index = target_->classes_indexes.AllocateIndex(); target_->classes_map.emplace(q->orig_index, q); q->access_flags = p->access_flags; q->super_class = type(p->super_class); q->interfaces = typeList(p->interfaces); q->source_file = string(p->source_file); q->annotations = directory(p->annotations); q->static_init = array(p->static_init);
            for (auto f : p->static_fields) { auto n = target_->Alloc<ir::EncodedField>(); n->decl = field(f->decl); n->access_flags = f->access_flags; q->static_fields.push_back(n); }
            for (auto f : p->instance_fields) { auto n = target_->Alloc<ir::EncodedField>(); n->decl = field(f->decl); n->access_flags = f->access_flags; q->instance_fields.push_back(n); }
            for (auto m : p->direct_methods) q->direct_methods.push_back(encodedMethod(m));
            for (auto m : p->virtual_methods) q->virtual_methods.push_back(encodedMethod(m));
        }
    }
};
bool onResume(ir::MethodDecl* method) { return std::strcmp(method->name->c_str(), "onResume") == 0 && method->prototype->Signature() == "()V"; }
bool onCreate(ir::MethodDecl* method) { return std::strcmp(method->name->c_str(), "onCreate") == 0 && method->prototype->Signature() == "()V"; }
bool attachBaseContext(ir::MethodDecl* method) { return std::strcmp(method->name->c_str(), "attachBaseContext") == 0 && method->prototype->Signature() == "(Landroid/content/Context;)V"; }
bool instrumentable(ir::EncodedMethod* method) {
    return !(method->access_flags & (0x400 | 0x100 | 0x10 | 0x8)) && method->code != nullptr &&
           method->code->ins_count >= 1 && method->code->registers >= method->code->ins_count;
}
uint32_t thisRegister(lir::Bytecode* bytecode) {
    if (auto regs = dynamic_cast<lir::VRegList*>(bytecode->operands[0])) { require(!regs->registers.empty(), "DEX", "invoke-super arguments invalid"); return regs->registers[0]; }
    auto range = dynamic_cast<lir::VRegRange*>(bytecode->operands[0]); require(range && range->count >= 1, "DEX", "invoke-super/range arguments invalid"); return range->base_reg;
}
lir::Bytecode* findSuperCall(lir::CodeIr& code, ir::EncodedMethod* method, bool (*predicate)(ir::MethodDecl*)) {
    lir::Bytecode* call = nullptr; uint32_t originalThis = method->code->registers - method->code->ins_count;
    for (auto instruction : code.instructions) {
        auto bytecode = dynamic_cast<lir::Bytecode*>(instruction);
        if (bytecode && (bytecode->opcode == dex::OP_INVOKE_SUPER || bytecode->opcode == dex::OP_INVOKE_SUPER_RANGE)) {
            auto target = dynamic_cast<lir::Method*>(bytecode->operands[1]);
            if (target && predicate(target->ir_method) && thisRegister(bytecode) == originalThis) { call = bytecode; break; }
        }
    }
    return call;
}
bool hasSuperCall(ir::EncodedMethod* method, const std::shared_ptr<ir::DexFile>& ir, bool (*predicate)(ir::MethodDecl*)) {
    if (!instrumentable(method)) return false;
    lir::CodeIr code(method, ir);
    return findSuperCall(code, method, predicate) != nullptr;
}
void injectCall(ir::EncodedMethod* method, std::shared_ptr<ir::DexFile> ir, lir::CodeIr& code, lir::Bytecode* call,
                const char* parameterType, const char* methodName, int ratio) {
    slicer::AllocateScratchRegs allocate(2, false); require(allocate.Apply(&code), "DEX", "scratch allocation failed");
    auto i = allocate.ScratchRegs().begin(); uint32_t argument = *i++, ratioReg = *i;
    require(ratioReg == argument + 1 && ratioReg <= 255, "DEX", "injected call exceeds safe const/16 scratch register range");
    uint32_t actualThis = thisRegister(call);
    ir::Builder builder(ir); auto prototype = builder.GetProto(builder.GetType("V"), builder.GetTypeList({builder.GetType(parameterType), builder.GetType("I")}));
    auto target = builder.GetMethodDecl(builder.GetAsciiString(methodName), prototype, builder.GetType(kRuntimeClass));
    auto move = code.Alloc<lir::Bytecode>(); move->opcode = dex::OP_MOVE_OBJECT_FROM16; move->operands = {code.Alloc<lir::VReg>(argument), code.Alloc<lir::VReg>(actualThis)};
    auto constant = code.Alloc<lir::Bytecode>(); constant->opcode = dex::OP_CONST_16; constant->operands = {code.Alloc<lir::VReg>(ratioReg), code.Alloc<lir::Const32>(ratio)};
    auto invoke = code.Alloc<lir::Bytecode>(); invoke->opcode = dex::OP_INVOKE_STATIC_RANGE; invoke->operands = {code.Alloc<lir::VRegRange>(argument, 2), code.Alloc<lir::Method>(target, target->orig_index)};
    code.instructions.InsertAfter(call, move); code.instructions.InsertAfter(move, constant); code.instructions.InsertAfter(constant, invoke);
    method->code->outs_count = std::max<uint16_t>(method->code->outs_count, 2); code.Assemble();
}
void instrument(ir::EncodedMethod* method, std::shared_ptr<ir::DexFile> ir, int ratio) {
    require(instrumentable(method), "DEX", "unsafe final/native/abstract/static onResume in " + std::string(method->decl->parent->descriptor->c_str()));
    lir::CodeIr code(method, ir); lir::Bytecode* call = findSuperCall(code, method, onResume);
    require(call != nullptr, "DEX", "no safe invoke-super onResume for " + std::string(method->decl->parent->descriptor->c_str()));
    injectCall(method, ir, code, call, "Landroid/app/Activity;", "attach", ratio);
}
void instrumentApplication(ir::EncodedMethod* method, std::shared_ptr<ir::DexFile> ir, int ratio,
                           bool (*predicate)(ir::MethodDecl*)) {
    require(instrumentable(method), "DEX", "unsafe final/native/abstract/static Application hook method in " + std::string(method->decl->parent->descriptor->c_str()));
    lir::CodeIr code(method, ir); lir::Bytecode* call = findSuperCall(code, method, predicate);
    require(call != nullptr, "DEX", "no safe invoke-super Application hook call for " + std::string(method->decl->parent->descriptor->c_str()));
    injectCall(method, ir, code, call, "Landroid/app/Application;", "install", ratio);
}
bool applicationPatchable(const Bytes& input, const std::string& descriptor) {
    dex::Reader reader(input.data(), input.size()); reader.CreateFullIr(); auto ir = reader.GetIr();
    for (const auto& klass : ir->classes) if (descriptor == klass->type->descriptor->c_str()) {
        bool attach = false, create = false;
        for (auto method : klass->direct_methods) {
            if (attachBaseContext(method->decl) && hasSuperCall(method, ir, attachBaseContext)) attach = true;
            if (onCreate(method->decl) && hasSuperCall(method, ir, onCreate)) create = true;
        }
        for (auto method : klass->virtual_methods) {
            if (attachBaseContext(method->decl) && hasSuperCall(method, ir, attachBaseContext)) attach = true;
            if (onCreate(method->decl) && hasSuperCall(method, ir, onCreate)) create = true;
        }
        return attach || create;
    }
    return false;
}
struct Allocator : dex::Writer::Allocator { void* Allocate(size_t n) override { auto p = std::malloc(n); require(p != nullptr, "DEX", "DEX output allocation failed"); return p; } void Free(void* p) override { std::free(p); } };
struct HelperOverflow {};
struct BuiltDex { Bytes bytes; uint32_t patched = 0; };
BuiltDex buildDex(const Bytes& input, const std::set<std::string>& activities, const std::string& applicationClass, const Bytes* helper, int ratio) {
    BuiltDex result;
    {
        dex::Reader reader(input.data(), input.size()); reader.CreateFullIr(); auto ir = reader.GetIr();
        for (const auto& klass : ir->classes) {
            if (!applicationClass.empty() && applicationClass == klass->type->descriptor->c_str()) {
                auto patch = [&](bool (*predicate)(ir::MethodDecl*)) {
                    bool any = false;
                    for (auto method : klass->direct_methods) if (predicate(method->decl) && hasSuperCall(method, ir, predicate)) {
                        instrumentApplication(method, ir, ratio, predicate); ++result.patched; any = true;
                    }
                    for (auto method : klass->virtual_methods) if (predicate(method->decl) && hasSuperCall(method, ir, predicate)) {
                        instrumentApplication(method, ir, ratio, predicate); ++result.patched; any = true;
                    }
                    return any;
                };
                if (!patch(attachBaseContext)) patch(onCreate);
            } else if (applicationClass.empty() && activities.count(klass->type->descriptor->c_str())) {
                for (auto method : klass->direct_methods) if (onResume(method->decl)) { instrument(method, ir, ratio); ++result.patched; }
                for (auto method : klass->virtual_methods) if (onResume(method->decl)) { instrument(method, ir, ratio); ++result.patched; }
            }
        }
        if (helper) { dex::Reader hr(helper->data(), helper->size()); hr.CreateFullIr(); HelperImporter importer(hr.GetIr(), ir); importer.import(); if (ir->strings.size() >= 65535 || ir->types.size() >= 65535 || ir->protos.size() >= 65535 || ir->fields.size() >= 65535 || ir->methods.size() >= 65535) throw HelperOverflow{}; }
        require(ir->types.size() <= 65535 && ir->protos.size() <= 65535 && ir->fields.size() <= 65535 && ir->methods.size() <= 65535, "DEX", "instrumentation exceeds DEX 64K references");
        ir->Normalize();
        // Index growth can turn an original const-string into const-string/jumbo.
        for (const auto& method : ir->encoded_methods) if (method->code) {
            bool needsJumbo = false; auto instructions = method->code->instructions;
            for (size_t pc = 0; pc < instructions.size();) { if ((instructions[pc] & 255) == dex::OP_CONST_STRING) { auto original = instructions[pc + 1]; auto found = ir->strings_map.find(original); require(found != ir->strings_map.end(), "DEX", "const-string index missing"); if (found->second->index > 65535) needsJumbo = true; } pc += dex::GetWidthFromBytecode(instructions.data() + pc); }
            if (needsJumbo) { lir::CodeIr code(method.get(), ir); for (auto instruction : code.instructions) if (auto bytecode = dynamic_cast<lir::Bytecode*>(instruction)) if (bytecode->opcode == dex::OP_CONST_STRING && bytecode->CastOperand<lir::String>(1)->ir_string->index > 65535) bytecode->opcode = dex::OP_CONST_STRING_JUMBO; code.Assemble(); }
        }
        Allocator allocator; dex::Writer writer(ir); size_t size = 0; uint8_t* image = writer.CreateImage(&allocator, &size); result.bytes.assign(image, image + size); allocator.Free(image);
        set32(result.bytes, 32, result.bytes.size()); Bytes sha(20); require(mbedtls_sha1(result.bytes.data() + 32, result.bytes.size() - 32, sha.data()) == 0, "DEX", "DEX SHA-1 update failed"); std::copy(sha.begin(), sha.end(), result.bytes.begin() + 12); set32(result.bytes, 8, ::adler32(::adler32(0, Z_NULL, 0), result.bytes.data() + 12, result.bytes.size() - 12));
    }
    return result;
}
void readBack(const Bytes& bytes) {
    DexView view(bytes); dex::Reader reader(bytes.data(), bytes.size()); reader.CreateFullIr(); auto ir = reader.GetIr();
    for (const auto& method : ir->encoded_methods) if (method->code) { lir::CodeIr code(method.get(), ir); }
}
}
void validateDex(const Bytes& bytes) { DexView view(bytes); }
DexResult transformDexes(ZipArchive& input, const Bytes& helper, int ratio, const std::string& applicationClass, const std::string& work, const ItemProgress& onItem) {
    require(ratio >= 0 && ratio <= 999, "DEX", "ratioTenths must be 0..999"); require(helper.size() <= kChunk, "DEX", "helper exceeds 1 MiB budget");
    DexView helperView(helper); std::set<std::string> helperClasses; for (const auto& c : helperView.classes) helperClasses.insert(c.descriptor);
    require(helperClasses == std::set<std::string>{kRuntimeClass, kMathClass, kSignatureClass} && helperView.classes.size() == 3, "DEX", "runtime helper must define exactly the three approved classes");
    auto names = input.dexNames(); std::unordered_map<std::string, ClassMeta> graph;
    const size_t totalWork = names.size() * 2;
    for (size_t i = 0; i < names.size(); ++i) {
        Bytes bytes = input.read(*input.find(names[i]), 128 * kChunk); DexView view(bytes, i);
        for (const auto& c : view.classes) { require(c.descriptor != kRuntimeClass && c.descriptor != kMathClass && c.descriptor != kSignatureClass, "DEX", "already-patched APK must not be processed again"); require(graph.emplace(c.descriptor, c).second, "DEX", "duplicate cross-DEX class definition: " + c.descriptor); }
        if (onItem) onItem(i + 1, totalWork);
    }
    auto isFrameworkActivity = [](const std::string& name) {
        static const std::set<std::string> kBases = {
            "Landroid/app/Activity;",
            "Landroid/app/ListActivity;",
            "Landroid/app/TabActivity;",
            "Landroid/app/ExpandableListActivity;",
            "Landroid/app/ActivityGroup;",
            "Landroid/app/AliasActivity;",
            "Landroid/app/LauncherActivity;",
            "Landroid/app/NativeActivity;",
            "Landroid/preference/PreferenceActivity;",
            "Landroid/accounts/AccountAuthenticatorActivity;",
        };
        return kBases.count(name) > 0;
    };
    std::unordered_map<std::string, uint8_t> colors; std::unordered_map<std::string, bool> isActivity;
    std::function<bool(const std::string&)> visit = [&](const std::string& name) {
        if (isFrameworkActivity(name)) return true; auto node = graph.find(name); if (node == graph.end()) return false; uint8_t color = colors[name]; require(color != 1, "DEX", "class inheritance cycle: " + name); if (color == 2) return isActivity[name]; colors[name] = 1; bool result = visit(node->second.super); colors[name] = 2; isActivity[name] = result; return result;
    };
    std::vector<std::set<std::string>> activities(names.size());
    for (const auto& pair : graph) if (visit(pair.first) && !(pair.second.flags & (0x200 | 0x400)) && !isFrameworkActivity(pair.first)) activities[pair.second.dexIndex].insert(pair.first);

    int applicationDex = -1;
    if (!applicationClass.empty() && applicationClass != "Landroid/app/Application;") {
        auto node = graph.find(applicationClass);
        if (node != graph.end()) {
            bool isApplication = false; std::set<std::string> seen; std::string current = applicationClass;
            while (!current.empty()) {
                if (current == "Landroid/app/Application;") { isApplication = true; break; }
                require(seen.insert(current).second, "DEX", "class inheritance cycle: " + current);
                auto parent = graph.find(current); if (parent == graph.end()) break;
                current = parent->second.super;
            }
            if (isApplication) applicationDex = static_cast<int>(node->second.dexIndex);
        }
    }
    bool useLifecycle = false;
    if (applicationDex >= 0) {
        Bytes bytes = input.read(*input.find(names[applicationDex]), 128 * kChunk);
        useLifecycle = applicationPatchable(bytes, applicationClass);
    }

    DexResult result; bool appendHelper = false;
    for (size_t i = 0; i < names.size(); ++i) {
        const bool patchApplication = useLifecycle && i == static_cast<size_t>(applicationDex);
        const bool patchActivities = !useLifecycle && !activities[i].empty();
        bool merge = i == 0;
        if (!patchApplication && !patchActivities && !merge) {
            if (onItem) onItem(names.size() + i + 1, totalWork);
            continue;
        }
        Bytes bytes = input.read(*input.find(names[i]), 128 * kChunk);
        if (merge && (u32(bytes, 56) >= 65535 || u32(bytes, 64) >= 65535 || u32(bytes, 72) >= 65535 || u32(bytes, 80) >= 65535 || u32(bytes, 88) >= 65535)) { merge = false; appendHelper = true; }
        if (!patchApplication && !patchActivities && !merge) {
            if (onItem) onItem(names.size() + i + 1, totalWork);
            continue;
        }
        const std::set<std::string> emptyActivities;
        BuiltDex built;
        try { built = buildDex(bytes, patchActivities ? activities[i] : emptyActivities, patchApplication ? applicationClass : std::string{}, merge ? &helper : nullptr, ratio); }
        catch (const HelperOverflow&) { require(i == 0, "DEX", "unexpected helper overflow"); appendHelper = true; merge = false; built = buildDex(bytes, patchActivities ? activities[i] : emptyActivities, patchApplication ? applicationClass : std::string{}, nullptr, ratio); }
        if (patchApplication) result.patchedApplication += built.patched;
        else result.patchedActivities += built.patched;
        if (!built.patched && !merge) {
            if (onItem) onItem(names.size() + i + 1, totalWork);
            continue;
        }
        readBack(built.bytes); std::string path = work + "/" + names[i]; { WriteFile output(path); output.write(built.bytes); output.sync(); } result.replacements.emplace(names[i], path);
        if (onItem) onItem(names.size() + i + 1, totalWork);
    }
    require(useLifecycle ? result.patchedApplication > 0 : result.patchedActivities > 0, "DEX", useLifecycle ? "no safely patchable Application.onCreate()V" : "no Activity has a safely patchable onResume()V");
    if (appendHelper) { std::string name = "classes" + std::to_string(names.size() + 1) + ".dex", path = work + "/" + name; readBack(helper); { WriteFile output(path); output.write(helper); output.sync(); } result.replacements.emplace(name, path); result.helperDexMode = "appended_dex"; }
    else result.helperDexMode = "merged_primary";
    return result;
}}
