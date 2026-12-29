#pragma once

/// base
#include "component/renderer/primitive/base/IPrimitive.h"
#include "component/renderer/primitive/base/PrimitiveMeshRendererBase.h"

namespace OriGine {

/// <summary>
/// プリミティブ形状を描画するためのメッシュレンダラー
/// </summary>
template <Primitive::IsPrimitive PrimType>
class PrimitiveMeshRenderer
    : public PrimitiveMeshRendererBase {
public:
    PrimitiveMeshRenderer() : PrimitiveMeshRendererBase() {}
    PrimitiveMeshRenderer(const std::vector<TextureColorMesh>& _meshGroup) : PrimitiveMeshRendererBase(_meshGroup) {}
    PrimitiveMeshRenderer(const std::shared_ptr<std::vector<TextureColorMesh>>& _meshGroup) : PrimitiveMeshRendererBase(_meshGroup) {}


    // Initialize / Edit はここでは実装を持たない。BoxRenderer等の具象クラス側が
    // 自分の非仮想メンバとして実装を提供する(Phase 3 3B。旧: ここで改めて=0と
    // 再宣言することで「PrimitiveMeshRenderer<T>自身も引き続き抽象クラスである」ことを
    // 明示していたが、非仮想化に伴い抽象クラスという概念自体が無くなったため削除した)。

    inline void Finalize();

    using PrimitiveType = PrimType;

    /// <summary>
    /// 自身のプリミティブ情報をもとにメッシュを作成
    /// </summary>
    void CreateMesh(TextureColorMesh* _mesh) {
        primitive_.CreateMesh(_mesh);
    }

    /// <summary>
    /// 自分の頂点・インデックスバッファが無ければ作る。まとめて描く間は型ごとの共有の形を使うので、
    /// 個別に描く・レイトレーシング・ピッキングで中身が要る側が呼ぶ。GPU リソースを作るのでメインスレッドから呼ぶこと
    /// </summary>
    void EnsureMesh() {
        if (meshGroup_->empty()) {
            meshGroup_->emplace_back();
            CreateMesh(&meshGroup_->back());
        }
    }

    /// <summary>形状を変えた後に呼ぶ。自分のメッシュは、まだ作っていなければ何もしない(作る時に新しい形が使われる)</summary>
    void RebuildMesh() {
        instanceHandle_ = {}; // まとめて描いている場合は、次のフレームで新しい形の組へ移る(古い番号は RemoveUnsynced が回収する)
        if (!meshGroup_->empty()) {
            CreateMesh(&meshGroup_->back());
        }
    }

protected:
    PrimType primitive_; // 描画対象となる形状データ本体

public:
    const PrimType& GetPrimitive() const {
        return primitive_;
    }
    PrimType& GetPrimitive() {
        return primitive_;
    }
};

template <Primitive::IsPrimitive PrimType>
inline void PrimitiveMeshRenderer<PrimType>::Finalize() {
    // 保持しているメッシュを解放する
    for (auto& mesh : *meshGroup_) {
        mesh.Finalize();
    }
    meshGroup_.reset();
}

} // namespace OriGine
