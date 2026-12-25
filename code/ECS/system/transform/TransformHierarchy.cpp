#include "TransformHierarchy.h"

/// stl
#include <algorithm>
#include <cmath>
#include <utility>

using namespace OriGine;

bool TransformHierarchy::HasPose(EntityRef _entity) const {
    const EntityRecord* record = std::as_const(entityRepository_).GetRecord(_entity);
    return record && record->archetype_ && (record->archetype_->componentMask_ & PoseComponentMask()) == PoseComponentMask();
}

bool TransformHierarchy::SetParent(EntityRef _child, EntityRef _parent) {
    if (_child == _parent || !HasPose(_child) || !HasPose(_parent)) {
        return false;
    }
    for (EntityRef ancestor = _parent; ancestor.IsValid(); ancestor = GetParent(ancestor)) {
        if (ancestor == _child) {
            return false;
        }
    }
    // 古い Node の後始末は子の Parent を外すことがあるので、Parent を付ける前に済ませる
    EnsureNode(_child);
    EnsureNode(_parent);
    if (!componentRepository_.GetComponent<Parent>(entityRepository_, _child)
        && !componentRepository_.AddComponentToEntity(entityRepository_, _child.index_, Parent{})) {
        return false;
    }
    componentRepository_.GetComponent<Parent>(entityRepository_, _child)->ref_ = _parent;

    if (nodes_[_child.index_].parent == _parent) {
        return true;
    }
    Unlink(_child);
    nodes_[_child.index_].parent = _parent;
    nodes_[_parent.index_].children.push_back(_child);
    SetDepth(_child.index_, nodes_[_parent.index_].depth + 1);
    return true;
}

void TransformHierarchy::ClearParent(EntityRef _child) {
    const bool linked = GetParent(_child).IsValid();
    Unlink(_child);

    if (!componentRepository_.GetComponent<Parent>(entityRepository_, _child)) {
        return;
    }
    Matrix* matrix       = componentRepository_.GetComponent<Matrix>(entityRepository_, _child);
    Scale* scale         = componentRepository_.GetComponent<Scale>(entityRepository_, _child);
    Rotate* rotate       = componentRepository_.GetComponent<Rotate>(entityRepository_, _child);
    Translate* translate = componentRepository_.GetComponent<Translate>(entityRepository_, _child);
    if (linked && matrix && scale && rotate && translate) {
        const Vec3f worldScale = matrix->GetWorldScale();
        constexpr float kMinDecomposableScale = 1e-4f;
        if ((std::min)({worldScale[X], worldScale[Y], worldScale[Z]}) < kMinDecomposableScale) {
            // 潰れた軸があると行列から回転を取り出せず、分解が単位値を返して原点に飛ぶ。合成済みの値をそのまま使う
            scale->value     = worldScale;
            rotate->value    = nodes_[_child.index_].worldRotate;
            translate->value = matrix->GetWorldTranslate();
        } else {
            matrix->value.decomposeMatrixToComponents(scale->value, rotate->value, translate->value);
        }
    }
    componentRepository_.RemoveComponentFromEntity<Parent>(entityRepository_, _child.index_);
}

bool TransformHierarchy::SetParentKeepWorld(EntityRef _child, EntityRef _parent) {
    const Matrix* childMatrix = componentRepository_.GetComponent<Matrix>(entityRepository_, _child);
    if (!childMatrix) {
        return false;
    }
    // SetParent は子を別の Chunk に移すことがあるので、値で控えてから呼ぶ
    const Matrix4x4 world = childMatrix->value;
    if (!SetParent(_child, _parent)) {
        return false;
    }
    const Matrix* parentMatrix  = componentRepository_.GetComponent<Matrix>(entityRepository_, _parent);
    const Vec3f worldScale      = Vec3f(Vec3f(world[0]).length(), Vec3f(world[1]).length(), Vec3f(world[2]).length());
    const Vec3f parentScale     = parentMatrix->GetWorldScale();
    constexpr float kMinScale   = 1e-4f;
    if ((std::min)({worldScale[X], worldScale[Y], worldScale[Z], parentScale[X], parentScale[Y], parentScale[Z]}) < kMinScale) {
        return true; // 逆行列か分解が壊れる。親子付けだけ行い、ローカル値はそのまま残す
    }
    const Matrix4x4 local = world * Matrix4x4::Inverse(parentMatrix->value);
    local.decomposeMatrixToComponents(
        componentRepository_.GetComponent<Scale>(entityRepository_, _child)->value,
        componentRepository_.GetComponent<Rotate>(entityRepository_, _child)->value,
        componentRepository_.GetComponent<Translate>(entityRepository_, _child)->value);
    return true;
}

void TransformHierarchy::Remove(EntityRef _entity) {
    if (const Node* node = FindNode(_entity)) {
        // ClearParent は nodes_ を伸ばさないので node は有効なまま
        while (!node->children.empty()) {
            ClearParent(node->children.back());
        }
    }
    ClearParent(_entity);
    if (FindNode(_entity)) {
        nodes_[_entity.index_] = Node{};
    }
}

EntityRef TransformHierarchy::GetParent(EntityRef _child) const {
    const Node* node = FindNode(_child);
    return node ? node->parent : EntityRef{};
}

const std::vector<EntityRef>& TransformHierarchy::GetChildren(EntityRef _parent) const {
    static const std::vector<EntityRef> kEmpty;
    const Node* node = FindNode(_parent);
    return node ? node->children : kEmpty;
}

uint32_t TransformHierarchy::GetDepth(EntityRef _entity) const {
    const Node* node = FindNode(_entity);
    return node ? node->depth : 0;
}

const Quaternion* TransformHierarchy::GetWorldRotate(EntityRef _entity) const {
    const Node* node = FindNode(_entity);
    if (node && node->parent.IsValid()) {
        return &node->worldRotate;
    }
    const Rotate* rotate = componentRepository_.GetComponent<Rotate>(entityRepository_, _entity);
    return rotate ? &rotate->value : nullptr;
}

Vec3f TransformHierarchy::ToParentSpace(EntityRef _child, const Vec3f& _worldDelta) const {
    const EntityRef parent = GetParent(_child);
    const Matrix* matrix   = parent.IsValid() ? componentRepository_.GetComponent<Matrix>(entityRepository_, parent) : nullptr;
    if (!matrix) {
        return _worldDelta;
    }
    // 移動量に平行移動は関係ないので 3x3 だけを逆に解く(クラメルの公式)
    const Vec3f r0  = Vec3f(matrix->value[0]);
    const Vec3f r1  = Vec3f(matrix->value[1]);
    const Vec3f r2  = Vec3f(matrix->value[2]);
    const float det = r0.dot(r1.cross(r2));
    if (std::fabs(det) < 1e-12f) {
        return Vec3f(0.f, 0.f, 0.f);
    }
    return Vec3f(_worldDelta.dot(r1.cross(r2)), _worldDelta.dot(r2.cross(r0)), _worldDelta.dot(r0.cross(r1))) / det;
}

void TransformHierarchy::SetWorldRotate(EntityRef _child, const Quaternion& _rotate) {
    if (FindNode(_child)) {
        nodes_[_child.index_].worldRotate = _rotate;
    }
}

void TransformHierarchy::EnsureNode(EntityRef _entity) {
    if (_entity.index_ >= nodes_.size()) {
        nodes_.resize(_entity.index_ + 1);
    }
    if (nodes_[_entity.index_].self == _entity) {
        return;
    }
    // Scene を通さずに消された Entity の Node が残っていれば、先に片付ける
    if (nodes_[_entity.index_].self.IsValid()) {
        Remove(nodes_[_entity.index_].self);
    }
    nodes_[_entity.index_].self = _entity;
}

void TransformHierarchy::Unlink(EntityRef _child) {
    const EntityRef parent = GetParent(_child);
    if (!parent.IsValid()) {
        return;
    }
    if (FindNode(parent)) {
        auto& children = nodes_[parent.index_].children;
        // 後ろから探すのは、Remove が末尾の子から外すため(子が多い親を消しても2乗にならない)
        if (auto itr = std::find(children.rbegin(), children.rend(), _child); itr != children.rend()) {
            children.erase(std::next(itr).base());
        }
    }
    nodes_[_child.index_].parent = EntityRef{};
    SetDepth(_child.index_, 0);
}

void TransformHierarchy::SetDepth(uint32_t _index, uint32_t _depth) {
    std::vector<std::pair<uint32_t, uint32_t>> stack{{_index, _depth}};
    while (!stack.empty()) {
        const auto [index, depth] = stack.back();
        stack.pop_back();

        Node& node = nodes_[index];
        if (node.depth > 0) {
            auto& level                              = levels_[node.depth - 1];
            const EntityRef last                     = level.back();
            level[node.indexInLevel]                 = last;
            nodes_[last.index_].indexInLevel         = node.indexInLevel;
            level.pop_back();
        }
        node.depth = depth;
        if (depth > 0) {
            if (levels_.size() < depth) {
                levels_.resize(depth);
            }
            node.indexInLevel = static_cast<uint32_t>(levels_[depth - 1].size());
            levels_[depth - 1].push_back(node.self);
        }
        for (const EntityRef& child : node.children) {
            stack.push_back({child.index_, depth + 1});
        }
    }
}
