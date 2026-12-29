#pragma once

/// stl
#include <cstdint>
#include <vector>

/// ECS
#include "component/ComponentRepository.h"
#include "component/transform/TransformComponents.h"
#include "entity/EntityRepository.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// 座標の親子関係と、深さごとの Entity の配列を持つ。
/// 深さを親子関係が変わったときだけ更新することで、毎フレームの行列計算は配列を浅い順に回すだけで済む。
/// Component の追加・削除(Parent)を行うので、Archetype の走査中に呼んではいけない。
/// EntityRepository::SetParent(寿命と保存の親子)とは別物
/// </summary>
class ORIGINE_API TransformHierarchy final {
public:
    TransformHierarchy(EntityRepository& _entityRepository, ComponentRepository& _componentRepository)
        : entityRepository_(_entityRepository), componentRepository_(_componentRepository) {}

    /// <summary>
    /// _child の親を _parent にする(付け替え可)。ローカルの S/R/T はそのままで、以後は親基準になる。
    /// どちらかが姿勢4型を持たない、自分自身、_parent が _child の子孫なら false
    /// </summary>
    bool SetParent(EntityRef _child, EntityRef _parent);

    /// <summary>
    /// SetParent の後、ローカルの S/R/T を今のワールド姿勢から計算し直して見た目の位置を保つ(エディタ用)。
    /// _child と _parent の Matrix が計算済みであること。せん断とスケール 0 の親では近似できず、その場合の精度は ClearParent と同じ
    /// </summary>
    bool SetParentKeepWorld(EntityRef _child, EntityRef _parent);

    /// <summary>
    /// 親なしに戻す。最後に計算したワールド行列を S/R/T に分解して書くので見た目の位置が残る。
    /// S/R/T ではせん断を表せないため、回転した子に非一様スケールの親が掛かっていた場合は近似になる
    /// </summary>
    void ClearParent(EntityRef _child);

    /// <summary>Entity が消える/姿勢を失う前に呼ぶ。子と自分を親なしに戻して配列から外す</summary>
    void Remove(EntityRef _entity);

    /// <summary>Scene 終了時用。Component は触らない</summary>
    void Clear() {
        nodes_.clear();
        levels_.clear();
    }

    bool HasPose(EntityRef _entity) const;
    /// <returns>親。親なしなら無効な EntityRef</returns>
    EntityRef GetParent(EntityRef _child) const;
    const std::vector<EntityRef>& GetChildren(EntityRef _parent) const;
    /// <returns>親なしは 0</returns>
    uint32_t GetDepth(EntityRef _entity) const;
    /// <summary>添字 0 が深さ1。浅い順に処理すれば親の行列が必ず先に決まる</summary>
    const std::vector<std::vector<EntityRef>>& GetLevels() const { return levels_; }

    /// <summary>
    /// ワールド回転(行列から分解すると値がずれるのでクォータニオンのまま合成する)。
    /// 親ありは直近の TransformSystem が合成した値、親なしは Rotate そのもの。Rotate が無ければ nullptr。
    /// ポインタは SetParent と構造変更で無効になるので保持しない
    /// </summary>
    const Quaternion* GetWorldRotate(EntityRef _entity) const;
    /// <summary>
    /// ワールド基準の移動量を、_child の Translate に足せる親基準の移動量に直す。
    /// 物理の移動量と押し戻し量はワールド基準だが、親のいる Entity の Translate は親基準のため。
    /// 親の行列は直近の TransformSystem の値。親なしはそのまま、親のスケールが 0 なら動かしようがないので 0 を返す
    /// </summary>
    Vec3f ToParentSpace(EntityRef _child, const Vec3f& _worldDelta) const;
    /// <summary>TransformSystem 用</summary>
    void SetWorldRotate(EntityRef _child, const Quaternion& _rotate);

private:
    struct Node {
        EntityRef self; // スロットが再利用されたことを世代で見分ける
        EntityRef parent;
        uint32_t depth        = 0;
        uint32_t indexInLevel = 0; // levels_[depth - 1] 内の位置(O(1) で抜くため)
        std::vector<EntityRef> children;
        Quaternion worldRotate = {0.0f, 0.0f, 0.0f, 1.0f};
    };

    const Node* FindNode(EntityRef _entity) const {
        return _entity.index_ < nodes_.size() && nodes_[_entity.index_].self == _entity ? &nodes_[_entity.index_] : nullptr;
    }
    /// <summary>無ければ作る。nodes_ が伸びるので、呼ぶ前に取った Node のポインタは使えなくなる</summary>
    void EnsureNode(EntityRef _entity);
    void Unlink(EntityRef _child);
    /// <summary>自分と子孫全員の深さと所属配列を直す</summary>
    void SetDepth(uint32_t _index, uint32_t _depth);

    EntityRepository& entityRepository_;
    ComponentRepository& componentRepository_;
    std::vector<Node> nodes_; // EntityId 添字
    std::vector<std::vector<EntityRef>> levels_;
};

} // namespace OriGine
