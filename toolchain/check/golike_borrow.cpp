// Part of the Carbon Language project, under the Apache License v2.0 with LLVM
// Exceptions. See /LICENSE for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "toolchain/check/golike_borrow.h"

#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Type.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "toolchain/sem_ir/function.h"
#include "toolchain/sem_ir/inst_categories.h"
#include "toolchain/sem_ir/pattern.h"
#include "toolchain/sem_ir/typed_insts.h"

namespace Carbon::Check {

namespace {

// What a value borrows: a place, or whatever another expression borrows.
struct BorrowSource {
  // For a direct borrow, the borrowed place and where it's borrowed.
  SemIR::InstId place_id = SemIR::InstId::None;
  bool is_mutable = false;
  SemIR::InstId origin_id = SemIR::InstId::None;
  // Otherwise, the expression whose borrows the value has.
  SemIR::InstId from_id = SemIR::InstId::None;
};

struct UseRecord {
  SemIR::InstId at_id;
  GoLikeUse use;
};

// What the hooks record for one file.
struct BorrowState {
  llvm::SmallVector<UseRecord> uses;
  llvm::DenseMap<int32_t, llvm::SmallVector<BorrowSource, 1>> borrows;
  llvm::DenseMap<int32_t, uint8_t> type_flags;
};

// One state per SemIR file being checked.
// TODO: Keep this in `Context` instead.
auto GetState(Context& context) -> BorrowState& {
  static std::mutex mutex;
  static llvm::DenseMap<const SemIR::File*, std::unique_ptr<BorrowState>>
      states;
  std::lock_guard<std::mutex> lock(mutex);
  auto& state = states[&context.sem_ir()];
  if (!state) {
    state = std::make_unique<BorrowState>();
  }
  return *state;
}

constexpr uint8_t BorrowFlag = 1;
constexpr uint8_t MoveOnlyFlag = 2;

// The flags of a C++ type. Only the runtime's own templates, and Carbon
// classes exported to C++, are looked into.
auto ClangTypeFlags(clang::QualType type, int depth) -> uint8_t {
  if (depth > 8 || type.isNull()) {
    return 0;
  }
  type = type.getCanonicalType();
  if (type->isPointerType() || type->isReferenceType()) {
    return BorrowFlag;
  }
  const auto* record = type->getAsCXXRecordDecl();
  if (!record) {
    return 0;
  }
  const auto* ns = llvm::dyn_cast_or_null<clang::NamespaceDecl>(
      record->getEnclosingNamespaceContext());
  if (!ns) {
    return 0;
  }
  llvm::StringRef name = record->getName();
  uint8_t flags = 0;
  if (ns->getName() == "golike") {
    if (name == "View" || name == "Slice") {
      return BorrowFlag;
    }
    if (name == "Vec" || name == "Map" || name == "Box") {
      flags |= MoveOnlyFlag;
    }
    if (name == "Vec" || name == "Map" || name == "Box" || name == "Tuple2" ||
        name == "Tuple3" || name == "Elem") {
      if (const auto* spec =
              llvm::dyn_cast<clang::ClassTemplateSpecializationDecl>(record)) {
        for (const auto& arg : spec->getTemplateArgs().asArray()) {
          if (arg.getKind() == clang::TemplateArgument::Type) {
            auto arg_flags = ClangTypeFlags(arg.getAsType(), depth + 1);
            // A container of borrows borrows; a container is move-only
            // whatever it holds.
            flags |= arg_flags & (name.starts_with("Tuple") || name == "Elem"
                                      ? (BorrowFlag | MoveOnlyFlag)
                                      : BorrowFlag);
          }
        }
      }
    }
    return flags;
  }
  // A Carbon class exported to C++, such as a struct in a runtime tuple.
  bool is_carbon = false;
  for (const auto* dc = record->getDeclContext(); dc; dc = dc->getParent()) {
    if (const auto* outer = llvm::dyn_cast<clang::NamespaceDecl>(dc)) {
      is_carbon |= outer->getName() == "Carbon";
    }
  }
  if (is_carbon && record->hasDefinition()) {
    for (const auto* field : record->fields()) {
      flags |= ClangTypeFlags(field->getType(), depth + 1);
    }
  }
  return flags;
}

auto TypeFlags(Context& context, SemIR::TypeId type_id, int depth)
    -> uint8_t {
  if (depth > 8 || !type_id.has_value() ||
      type_id == SemIR::ErrorInst::TypeId ||
      context.types().GetConstantId(type_id).is_symbolic()) {
    return 0;
  }
  auto& cache = GetState(context).type_flags;
  if (auto it = cache.find(type_id.index); it != cache.end()) {
    return it->second;
  }
  // Guards against recursive types.
  cache[type_id.index] = 0;
  uint8_t flags = 0;
  auto inst = context.types().GetAsInst(type_id);
  if (inst.Is<SemIR::PointerType>()) {
    flags = BorrowFlag;
  } else if (auto const_type = inst.TryAs<SemIR::ConstType>()) {
    flags = TypeFlags(
        context, context.types().GetTypeIdForTypeInstId(const_type->inner_id),
        depth + 1);
  } else if (auto tuple = inst.TryAs<SemIR::TupleType>()) {
    for (auto element_id :
         context.inst_blocks().Get(tuple->type_elements_id)) {
      flags |= TypeFlags(context,
                         context.types().GetTypeIdForTypeInstId(element_id),
                         depth + 1);
    }
  } else if (auto class_type = inst.TryAs<SemIR::ClassType>()) {
    const auto& class_info = context.classes().Get(class_type->class_id);
    const auto* clang_decl =
        context.clang_decls().Lookup(class_info.first_decl_id());
    if (clang_decl && clang_decl->is_imported) {
      if (const auto* record =
              llvm::dyn_cast<clang::CXXRecordDecl>(clang_decl->decl())) {
        flags = ClangTypeFlags(
            context.ast_context().getCanonicalTagType(record), depth);
      }
    } else if (context.types().IsComplete(type_id)) {
      auto repr_id = context.types().GetObjectRepr(type_id);
      if (auto repr =
              context.types().TryGetAs<SemIR::StructType>(repr_id)) {
        for (const auto& field :
             context.struct_type_fields().Get(repr->fields_id)) {
          flags |= TypeFlags(
              context, context.types().GetTypeIdForTypeInstId(field.type_inst_id),
              depth + 1);
        }
      }
    }
  }
  cache[type_id.index] = flags;
  return flags;
}

// The local variable or parameter that `inst_id` is a place in, if any, and
// whether it's the whole variable.
struct Root {
  SemIR::InstId entity_id = SemIR::InstId::None;
  bool whole = true;
};
auto GetRoot(const SemIR::File& ir, SemIR::InstId inst_id) -> Root {
  bool whole = true;
  for (int depth = 0; depth < 64 && inst_id.has_value(); ++depth) {
    auto inst = ir.insts().Get(inst_id);
    if (inst.Is<SemIR::VarStorage>()) {
      return {.entity_id = inst_id, .whole = whole};
    }
    if (auto binding = inst.TryAs<SemIR::AnyBinding>()) {
      if (binding->value_id.has_value() &&
          ir.insts().Is<SemIR::VarStorage>(binding->value_id)) {
        return {.entity_id = binding->value_id, .whole = whole};
      }
      return {.entity_id = inst_id, .whole = whole};
    }
    if (auto name_ref = inst.TryAs<SemIR::NameRef>()) {
      inst_id = name_ref->value_id;
    } else if (auto access = inst.TryAs<SemIR::ClassElementAccess>()) {
      inst_id = access->base_id;
      whole = false;
    } else if (auto access = inst.TryAs<SemIR::StructAccess>()) {
      inst_id = access->struct_id;
      whole = false;
    } else if (auto access = inst.TryAs<SemIR::TupleAccess>()) {
      inst_id = access->tuple_id;
      whole = false;
    } else if (auto value = inst.TryAs<SemIR::AcquireValue>()) {
      inst_id = value->value_id;
    } else if (auto ref = inst.TryAs<SemIR::ValueAsRef>()) {
      inst_id = ref->value_id;
    } else if (auto converted = inst.TryAs<SemIR::Converted>()) {
      inst_id = converted->result_id;
    } else if (auto compat = inst.TryAs<SemIR::AsCompatible>()) {
      inst_id = compat->source_id;
    } else if (auto tag = inst.TryAs<SemIR::RefTagExpr>()) {
      inst_id = tag->expr_id;
    } else if (auto splice = inst.TryAs<SemIR::SpliceBlock>()) {
      inst_id = splice->result_id;
    } else if (auto deref = inst.TryAs<SemIR::Deref>()) {
      inst_id = deref->pointer_id;
      whole = false;
    } else if (auto addr = inst.TryAs<SemIR::AddrOf>()) {
      inst_id = addr->lvalue_id;
    } else if (auto call = inst.TryAs<SemIR::Call>()) {
      // A C++ method returning a reference, such as `operator[]`: a place
      // in its object.
      if (auto bound = ir.insts().TryGetAs<SemIR::BoundMethod>(call->callee_id)) {
        inst_id = bound->object_id;
      } else {
        auto args = ir.inst_blocks().Get(call->args_id);
        if (args.empty() || !ir.insts().Is<SemIR::AddrOf>(args.front())) {
          return {};
        }
        inst_id = args.front();
      }
      whole = false;
    } else {
      return {};
    }
  }
  return {};
}

// What `inst_id`'s value borrows: direct borrows, and the variables whose
// borrows it has.
struct Borrows {
  llvm::SmallVector<BorrowSource> direct;
  llvm::SmallVector<SemIR::InstId> from_entities;
};
auto CollectBorrows(const SemIR::File& ir, const BorrowState& state,
                    SemIR::InstId inst_id, Borrows& out, int depth = 0)
    -> void {
  for (; depth < 64 && inst_id.has_value(); ++depth) {
    if (auto it = state.borrows.find(inst_id.index); it != state.borrows.end()) {
      for (const auto& source : it->second) {
        if (source.from_id.has_value()) {
          CollectBorrows(ir, state, source.from_id, out, depth + 1);
        } else {
          out.direct.push_back(source);
        }
      }
      return;
    }
    auto inst = ir.insts().Get(inst_id);
    if (inst.Is<SemIR::NameRef>()) {
      auto root = GetRoot(ir, inst_id);
      if (root.entity_id.has_value()) {
        out.from_entities.push_back(root.entity_id);
      }
      return;
    }
    if (auto access = inst.TryAs<SemIR::ClassElementAccess>()) {
      inst_id = access->base_id;
    } else if (auto access = inst.TryAs<SemIR::StructAccess>()) {
      inst_id = access->struct_id;
    } else if (auto access = inst.TryAs<SemIR::TupleAccess>()) {
      inst_id = access->tuple_id;
    } else if (auto value = inst.TryAs<SemIR::AcquireValue>()) {
      inst_id = value->value_id;
    } else if (auto ref = inst.TryAs<SemIR::ValueAsRef>()) {
      inst_id = ref->value_id;
    } else if (auto converted = inst.TryAs<SemIR::Converted>()) {
      inst_id = converted->result_id;
    } else if (auto compat = inst.TryAs<SemIR::AsCompatible>()) {
      inst_id = compat->source_id;
    } else if (auto tag = inst.TryAs<SemIR::RefTagExpr>()) {
      inst_id = tag->expr_id;
    } else if (auto splice = inst.TryAs<SemIR::SpliceBlock>()) {
      inst_id = splice->result_id;
    } else if (auto init = inst.TryAs<SemIR::ValueOfInitializer>()) {
      inst_id = init->init_id;
    } else if (auto temp = inst.TryAs<SemIR::Temporary>()) {
      inst_id = temp->init_id;
    } else if (auto mark = inst.TryAs<SemIR::MarkInPlaceInit>()) {
      inst_id = mark->src_id;
    } else if (auto deref = inst.TryAs<SemIR::Deref>()) {
      inst_id = deref->pointer_id;
    } else {
      return;
    }
  }
}

auto EntityName(Context& context, SemIR::InstId entity_id) -> std::string {
  auto entity_name_id = SemIR::EntityNameId::None;
  if (auto var = context.insts().TryGetAs<SemIR::VarStorage>(entity_id)) {
    if (var->pattern_id.has_value()) {
      entity_name_id =
          SemIR::GetFirstBindingNameFromPatternId(context.sem_ir(),
                                                  var->pattern_id);
    }
  } else if (auto binding =
                 context.insts().TryGetAs<SemIR::AnyBinding>(entity_id)) {
    entity_name_id = binding->entity_name_id;
  }
  if (!entity_name_id.has_value()) {
    return "a temporary";
  }
  auto name = context.names().GetFormatted(
      context.entity_names().Get(entity_name_id).name_id);
  if (name.starts_with("golike_")) {
    return "a temporary";
  }
  if (name == "self") {
    return "the receiver";
  }
  return ("`" + name + "`").str();
}

// --- The analysis -------------------------------------------------------

enum class EventKind : uint8_t { Read, MutBorrow, Move, Def };

struct Event {
  int index;
  EventKind kind;
  int entity;
  SemIR::InstId at_id;
  // For `Def`: whether it replaces the whole variable, and its borrows.
  bool whole = false;
  llvm::SmallVector<BorrowSource> direct;
  llvm::SmallVector<int> from_entities;
};

struct Loan {
  int holder;
  int place;
  bool is_mutable;
  int32_t origin;

  friend auto operator<(const Loan& a, const Loan& b) -> bool {
    return std::tie(a.holder, a.place, a.is_mutable, a.origin) <
           std::tie(b.holder, b.place, b.is_mutable, b.origin);
  }
  friend auto operator==(const Loan& a, const Loan& b) -> bool {
    return !(a < b) && !(b < a);
  }
};

struct FlowState {
  std::set<Loan> loans;
  // Each possibly moved variable, with where it was moved.
  std::set<std::pair<int, int32_t>> moved;

  friend auto operator==(const FlowState& a, const FlowState& b) -> bool {
    return a.loans == b.loans && a.moved == b.moved;
  }
};

class Analysis {
 public:
  Analysis(Context& context, const SemIR::Function& function)
      : context_(context), function_(function) {}

  auto Run() -> void;

 private:
  auto EntityIndex(SemIR::InstId entity_id) -> int {
    auto [it, inserted] =
        entity_index_.insert({entity_id.index, static_cast<int>(entities_.size())});
    if (inserted) {
      entities_.push_back(entity_id);
    }
    return it->second;
  }
  auto AddPositions(SemIR::InstBlockId block_id, int block, int& index)
      -> void;
  auto Transfer(const Event& event, FlowState& state) -> void;
  auto Check(const Event& event, const FlowState& state,
             const std::set<int>& live_after) -> void;

  Context& context_;
  const SemIR::Function& function_;
  llvm::DenseMap<int32_t, std::pair<int, int>> positions_;
  llvm::DenseMap<int32_t, int> entity_index_;
  llvm::SmallVector<SemIR::InstId> entities_;
  llvm::SmallVector<llvm::SmallVector<Event>> events_;
  std::set<std::pair<int, int32_t>> reported_;
};

auto Analysis::AddPositions(SemIR::InstBlockId block_id, int block,
                            int& index) -> void {
  for (auto inst_id : context_.inst_blocks().Get(block_id)) {
    int this_index = index++;
    positions_.insert({inst_id.index, {block, this_index}});
    if (auto splice = context_.insts().TryGetAs<SemIR::SpliceBlock>(inst_id)) {
      // The spliced instructions happen here.
      int nested = this_index;
      for (auto nested_id : context_.inst_blocks().Get(splice->block_id)) {
        positions_.insert({nested_id.index, {block, nested}});
      }
    }
  }
}

auto Analysis::Transfer(const Event& event, FlowState& state) -> void {
  if (event.kind == EventKind::Move) {
    state.moved.insert({event.entity, event.at_id.index});
    return;
  }
  if (event.kind != EventKind::Def) {
    return;
  }
  std::set<Loan> added;
  for (const auto& source : event.direct) {
    auto root = GetRoot(context_.sem_ir(), source.place_id);
    if (!root.entity_id.has_value()) {
      continue;
    }
    added.insert({.holder = event.entity,
                  .place = EntityIndex(root.entity_id),
                  .is_mutable = source.is_mutable,
                  .origin = source.origin_id.index});
  }
  for (int from : event.from_entities) {
    for (const auto& loan : state.loans) {
      if (loan.holder == from && loan.place != event.entity) {
        added.insert({.holder = event.entity,
                      .place = loan.place,
                      .is_mutable = loan.is_mutable,
                      .origin = loan.origin});
      }
    }
  }
  if (event.whole) {
    // Assigning the whole variable ends its borrows and makes it usable.
    std::erase_if(state.loans, [&](const Loan& loan) {
      return loan.holder == event.entity;
    });
    std::erase_if(state.moved, [&](const std::pair<int, int32_t>& moved) {
      return moved.first == event.entity;
    });
  }
  state.loans.insert(added.begin(), added.end());
}

auto Analysis::Check(const Event& event, const FlowState& state,
                     const std::set<int>& live_after) -> void {
  CARBON_DIAGNOSTIC(GoLikeUseAfterMove, Error,
                    "{0} is used after it was moved", std::string);
  CARBON_DIAGNOSTIC_LABEL(GoLikeMovedHere, "moved here");
  CARBON_DIAGNOSTIC(GoLikeBorrowConflict, Error,
                    "cannot {0} {1} while {2} borrows it{3}", std::string,
                    std::string, std::string, std::string);
  CARBON_DIAGNOSTIC_LABEL(GoLikeBorrowedHere, "borrowed here, by {0}",
                          std::string);

  bool reinitializes = event.kind == EventKind::Def && event.whole;
  if (!reinitializes) {
    for (const auto& [entity, origin] : state.moved) {
      if (entity != event.entity ||
          !reported_.insert({event.entity, origin}).second) {
        continue;
      }
      context_.emitter()
          .Build(SemIR::LocId(event.at_id), GoLikeUseAfterMove,
                 EntityName(context_, entities_[event.entity]))
          .Attach(SemIR::LocId(SemIR::InstId(origin)), GoLikeMovedHere)
          .Emit();
    }
  }

  bool modifies = event.kind != EventKind::Read;
  for (const auto& loan : state.loans) {
    if (loan.place != event.entity || loan.holder == event.entity ||
        !live_after.contains(loan.holder) ||
        (!loan.is_mutable && !modifies)) {
      continue;
    }
    if (!reported_.insert({event.entity, loan.origin}).second) {
      continue;
    }
    llvm::StringRef verb;
    switch (event.kind) {
      case EventKind::Read:
        verb = "use";
        break;
      case EventKind::MutBorrow:
        verb = "modify";
        break;
      case EventKind::Move:
        verb = "move";
        break;
      case EventKind::Def:
        verb = "assign to";
        break;
    }
    auto holder = EntityName(context_, entities_[loan.holder]);
    context_.emitter()
        .Build(SemIR::LocId(event.at_id), GoLikeBorrowConflict, verb.str(),
               EntityName(context_, entities_[event.entity]), holder,
               loan.is_mutable ? std::string(" mutably") : std::string())
        .Attach(SemIR::LocId(SemIR::InstId(loan.origin)), GoLikeBorrowedHere,
                holder)
        .Emit();
  }
}

auto Analysis::Run() -> void {
  const auto& ir = context_.sem_ir();
  auto& state = GetState(context_);
  int num_blocks = function_.body_block_ids.size();
  llvm::DenseMap<int32_t, int> block_index;
  for (auto [i, block_id] : llvm::enumerate(function_.body_block_ids)) {
    block_index.insert({block_id.index, static_cast<int>(i)});
  }
  for (auto [i, block_id] : llvm::enumerate(function_.body_block_ids)) {
    int index = 0;
    AddPositions(block_id, i, index);
  }

  // Gather the events, in each block.
  events_.resize(num_blocks);
  std::set<std::pair<int32_t, int>> recorded;
  auto add_use = [&](SemIR::InstId at_id, SemIR::InstId expr_id,
                     EventKind kind) {
    auto pos = positions_.find(at_id.index);
    if (pos == positions_.end()) {
      return;
    }
    auto root = GetRoot(ir, expr_id);
    if (!root.entity_id.has_value()) {
      return;
    }
    // Only a whole variable is moved: a value parameter is a borrow, and
    // moving out of a field leaves the rest usable (DESIGN.md U15).
    // TODO: Diagnose moving out of a borrow, and track moved fields.
    if (kind == EventKind::Move &&
        (!root.whole || !ir.insts().Is<SemIR::VarStorage>(root.entity_id))) {
      return;
    }
    // A conversion can be attempted more than once for the same expression.
    if (!recorded.insert({at_id.index, static_cast<int>(kind)}).second) {
      return;
    }
    events_[pos->second.first].push_back(
        {.index = pos->second.second,
         .kind = kind,
         .entity = EntityIndex(root.entity_id),
         .at_id = at_id});
  };
  for (const auto& use : state.uses) {
    add_use(use.at_id, use.at_id,
            use.use == GoLikeUse::Move ? EventKind::Move
            : use.use == GoLikeUse::MutBorrow ? EventKind::MutBorrow
                                              : EventKind::Read);
  }
  llvm::SmallVector<llvm::SmallVector<int>> successors(num_blocks);
  // The variables that assignments replace aren't read by them.
  llvm::DenseSet<int32_t> assigned;
  for (auto [index, pos] : positions_) {
    if (auto assign =
            ir.insts().TryGetAs<SemIR::Assign>(SemIR::InstId(index))) {
      assigned.insert(assign->lhs_id.index);
    }
  }
  for (auto [index, pos] : positions_) {
    SemIR::InstId inst_id(index);
    auto inst = ir.insts().Get(inst_id);
    if (inst.Is<SemIR::NameRef>() && !assigned.contains(inst_id.index)) {
      add_use(inst_id, inst_id, EventKind::Read);
    } else if (auto assign = inst.TryAs<SemIR::Assign>()) {
      auto root = GetRoot(ir, assign->lhs_id);
      if (!root.entity_id.has_value()) {
        continue;
      }
      Borrows borrows;
      CollectBorrows(ir, state, assign->rhs_id, borrows);
      Event event = {.index = pos.second,
                     .kind = EventKind::Def,
                     .entity = EntityIndex(root.entity_id),
                     .at_id = inst_id,
                     .whole = root.whole,
                     .direct = std::move(borrows.direct),
                     .from_entities = {}};
      for (auto from_id : borrows.from_entities) {
        event.from_entities.push_back(EntityIndex(from_id));
      }
      events_[pos.first].push_back(std::move(event));
    }
  }
  for (int block = 0; block < num_blocks; ++block) {
    for (auto inst_id :
         context_.inst_blocks().Get(function_.body_block_ids[block])) {
      auto inst = ir.insts().Get(inst_id);
      SemIR::InstBlockId target = SemIR::InstBlockId::None;
      if (auto branch = inst.TryAs<SemIR::Branch>()) {
        target = branch->target_id;
      } else if (auto branch = inst.TryAs<SemIR::BranchIf>()) {
        target = branch->target_id;
      } else if (auto branch = inst.TryAs<SemIR::BranchWithArg>()) {
        target = branch->target_id;
      }
      if (auto it = block_index.find(target.index); it != block_index.end()) {
        successors[block].push_back(it->second);
      }
    }
    // Uses come before the assignment they're part of.
    llvm::stable_sort(events_[block], [](const Event& a, const Event& b) {
      return std::make_pair(a.index, a.kind == EventKind::Def) <
             std::make_pair(b.index, b.kind == EventKind::Def);
    });
  }
  llvm::SmallVector<llvm::SmallVector<int>> predecessors(num_blocks);
  for (int block = 0; block < num_blocks; ++block) {
    for (int succ : successors[block]) {
      predecessors[succ].push_back(block);
    }
  }

  // Forward: the borrows in effect and the moved variables.
  llvm::SmallVector<FlowState> in(num_blocks);
  llvm::SmallVector<FlowState> out(num_blocks);
  for (bool changed = true; changed;) {
    changed = false;
    for (int block = 0; block < num_blocks; ++block) {
      FlowState state;
      for (int pred : predecessors[block]) {
        state.loans.insert(out[pred].loans.begin(), out[pred].loans.end());
        state.moved.insert(out[pred].moved.begin(), out[pred].moved.end());
      }
      in[block] = state;
      for (const auto& event : events_[block]) {
        Transfer(event, state);
      }
      if (!(state == out[block])) {
        out[block] = std::move(state);
        changed = true;
      }
    }
  }

  // Backward: the live variables.
  llvm::SmallVector<std::set<int>> live_in(num_blocks);
  auto live_through = [&](int block, std::set<int> live,
                          llvm::SmallVector<std::set<int>>* after) {
    if (after) {
      after->resize(events_[block].size());
    }
    for (int i = events_[block].size() - 1; i >= 0; --i) {
      const auto& event = events_[block][i];
      if (after) {
        (*after)[i] = live;
      }
      if (event.kind == EventKind::Def && event.whole) {
        live.erase(event.entity);
      } else {
        live.insert(event.entity);
      }
    }
    return live;
  };
  for (bool changed = true; changed;) {
    changed = false;
    for (int block = num_blocks - 1; block >= 0; --block) {
      std::set<int> live;
      for (int succ : successors[block]) {
        live.insert(live_in[succ].begin(), live_in[succ].end());
      }
      auto result = live_through(block, std::move(live), nullptr);
      if (result != live_in[block]) {
        live_in[block] = std::move(result);
        changed = true;
      }
    }
  }

  // Check each event.
  for (int block = 0; block < num_blocks; ++block) {
    std::set<int> live_out;
    for (int succ : successors[block]) {
      live_out.insert(live_in[succ].begin(), live_in[succ].end());
    }
    llvm::SmallVector<std::set<int>> live_after;
    live_through(block, std::move(live_out), &live_after);
    FlowState state = in[block];
    for (auto [i, event] : llvm::enumerate(events_[block])) {
      Check(event, state, live_after[i]);
      Transfer(event, state);
    }
  }
}

}  // namespace

auto GoLikeRecordUse(Context& context, SemIR::InstId expr_id, GoLikeUse use)
    -> void {
  if (!context.tokens().is_golike() || !expr_id.has_value()) {
    return;
  }
  GetState(context).uses.push_back({.at_id = expr_id, .use = use});
}

auto GoLikeRecordBorrow(Context& context, SemIR::InstId result_id,
                        SemIR::InstId place_id, bool is_mutable) -> void {
  if (!context.tokens().is_golike() || !result_id.has_value() ||
      !place_id.has_value()) {
    return;
  }
  GetState(context).borrows[result_id.index].push_back(
      {.place_id = place_id, .is_mutable = is_mutable, .origin_id = result_id});
}

auto GoLikeRecordBorrowsFrom(Context& context, SemIR::InstId result_id,
                             SemIR::InstId source_id) -> void {
  if (!context.tokens().is_golike() || !result_id.has_value() ||
      !source_id.has_value()) {
    return;
  }
  GetState(context).borrows[result_id.index].push_back({.from_id = source_id});
}

auto GoLikeRecordCallBorrows(Context& context, SemIR::InstId call_id,
                             SemIR::InstId self_id, bool self_is_mutable,
                             llvm::ArrayRef<SemIR::InstId> arg_ids) -> void {
  if (!context.tokens().is_golike() || !call_id.has_value() ||
      call_id == SemIR::ErrorInst::InstId ||
      !GoLikeIsBorrowType(context, context.insts().Get(call_id).type_id())) {
    return;
  }
  // F7: a method's result borrows from its receiver; a function's result
  // borrows what its arguments borrow.
  if (self_id.has_value()) {
    GoLikeRecordBorrow(context, call_id, self_id, self_is_mutable);
    GoLikeRecordBorrowsFrom(context, call_id, self_id);
    return;
  }
  for (auto arg_id : arg_ids) {
    GoLikeRecordBorrowsFrom(context, call_id, arg_id);
  }
  // Make sure the call has an entry, so that it doesn't look through to
  // anything else.
  GetState(context).borrows[call_id.index];
}

auto GoLikeIsMoveOnlyType(Context& context, SemIR::TypeId type_id) -> bool {
  return TypeFlags(context, context.types().GetUnqualifiedType(type_id), 0) &
         MoveOnlyFlag;
}

auto GoLikeIsBorrowType(Context& context, SemIR::TypeId type_id) -> bool {
  return TypeFlags(context, context.types().GetUnqualifiedType(type_id), 0) &
         BorrowFlag;
}

auto CheckGoLikeBorrows(Context& context, SemIR::FunctionId function_id)
    -> void {
  if (!context.tokens().is_golike()) {
    return;
  }
  const auto& function = context.functions().Get(function_id);
  if (function.body_block_ids.empty()) {
    return;
  }
  Analysis(context, function).Run();
}

}  // namespace Carbon::Check
