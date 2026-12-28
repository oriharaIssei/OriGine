#include "Model.h"

/// engine
#include "asset/AssetSystem.h"
// asset
#include "asset/TextureAsset.h"

namespace OriGine {

namespace {
/// <summary>描画側(InstancedMeshManager)と同じ順・同じ変換でメッシュを辿り、球を広げていく</summary>
void MergeNodeBounds(const ModelMeshData& _data, const ModelNode& _node, BoundingSphere& _bounds, bool& _isFirst) {
    auto itr = _data.meshGroup.find(_node.name);
    if (itr != _data.meshGroup.end()) {
        const EmbeddedTransform& transform = _node.transform;
        const BoundingSphere mesh = itr->second.GetBounds().Transformed(MakeMatrix4x4::Affine(transform.scale, transform.rotate, transform.translate));
        _bounds  = _isFirst ? mesh : BoundingSphere::Merge(_bounds, mesh);
        _isFirst = false;
    }
    for (const ModelNode& child : _node.children) {
        MergeNodeBounds(_data, child, _bounds, _isFirst);
    }
}
} // namespace

void ModelMeshData::PrepareForRendering() {
    bounds       = {};
    bool isFirst = true;
    MergeNodeBounds(*this, rootNode, bounds, isFirst);
}

void Model::LoadTexture(int32_t _part, const std::string& _texturePath) {
    materialData_[_part].texturePath   = _texturePath;
    materialData_[_part].textureIndex= AssetSystem::GetInstance()->GetManager<TextureAsset>()->LoadAsset(_texturePath);
}

void Skeleton::Update() {
    for (Joint& joint : this->joints) {
        joint.localMatrix = MakeMatrix4x4::Affine(joint.transform.scale, joint.transform.rotate, joint.transform.translate);

        if (joint.parent.has_value()) {
            joint.skeletonSpaceMatrix = joint.localMatrix * this->joints[*joint.parent].skeletonSpaceMatrix;
        } else {
            joint.skeletonSpaceMatrix = joint.localMatrix; // ルートジョイントはローカル行列がそのままスケルトン空間行列
        }
    }
}

void SkinCluster::UpdateMatrixPalette(const Skeleton& _skeleton) {
    for (size_t jointIndex = 0; jointIndex < _skeleton.joints.size(); ++jointIndex) {
        // このスキンクラスターが保持するバインドポーズ逆行列の範囲外のジョイントは対象外のため処理を打ち切る
        if (jointIndex >= this->inverseBindPoseMatrices.size()) {
            return;
        }
        auto& mat                            = this->skeletonMatrixPaletteBuffer_.openData_[jointIndex];
        mat.skeletonSpaceMat                 = this->inverseBindPoseMatrices[jointIndex] * _skeleton.joints[jointIndex].skeletonSpaceMatrix;
        mat.skeletonSpaceInverseTransposeMat = Matrix4x4::Transpose(Matrix4x4::Inverse(mat.skeletonSpaceMat));
    }

    this->skeletonMatrixPaletteBuffer_.ConvertToBuffer();
}

} // namespace OriGine
