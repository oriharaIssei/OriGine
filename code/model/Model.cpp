#include "Model.h"

/// engine
#include "asset/AssetSystem.h"
// asset
#include "asset/TextureAsset.h"

namespace OriGine {

namespace {
void CollectSubmeshes(ModelMeshData& _data, const ModelNode& _node) {
    auto itr = _data.meshGroup.find(_node.name);
    if (itr != _data.meshGroup.end()) {
        const EmbeddedTransform& transform = _node.transform;
        _data.submeshes.push_back({&itr->second, MakeMatrix4x4::Affine(transform.scale, transform.rotate, transform.translate)});
    }
    for (const ModelNode& child : _node.children) {
        CollectSubmeshes(_data, child);
    }
}
} // namespace

void ModelMeshData::PrepareForRendering() {
    submeshes.clear();
    CollectSubmeshes(*this, rootNode);
    bounds = {};
    for (size_t i = 0; i < submeshes.size(); ++i) {
        const BoundingSphere mesh = submeshes[i].mesh->GetBounds().Transformed(submeshes[i].local);
        bounds                    = i == 0 ? mesh : BoundingSphere::Merge(bounds, mesh);
    }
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
