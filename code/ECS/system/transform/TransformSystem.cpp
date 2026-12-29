#include "TransformSystem.h"

/// stl
#include <utility>

/// ECS
#include "system/QuerySystem.h"

/// profiler
#include "profiler/Profiler.h"

using namespace OriGine;

void TransformSystem::Update(EntityRepository& _entityRepository, ComponentRepository& _componentRepository, TransformHierarchy& _hierarchy) {
    PROFILE_SCOPE("TransformSystem");

    // 深さ 0: Parent を持たない Archetype の Chunk を直接走査する
    QueryDetail::ParallelForEachRowFiltered<QueryDetail::With<>, QueryDetail::Without<Parent>, Scale, Rotate, Translate, Matrix>(
        _componentRepository, 1024, [](EntityId, Scale& _scale, Rotate& _rotate, Translate& _translate, Matrix& _matrix) {
            // クォータニオンの長さが1からずれると拡大縮小が混ざるので、毎回正規化する
            _rotate.value = Quaternion::Normalize(_rotate.value);
            _matrix.value = MakeMatrix4x4::Affine(_scale.value, _rotate.value, _translate.value);
        });

    // 深さ 1 以上: 浅い順
    // ponytail: 1 スレッド。親のある Entity が数千を超えて重くなったら、深さごとに手分けする(同じ深さどうしは親子にならない)
    broken_.clear();
    for (const auto& level : _hierarchy.GetLevels()) {
        for (const EntityRef ref : level) {
            const Parent* parent       = _componentRepository.GetComponent<Parent>(_entityRepository, ref);
            const Matrix* parentMatrix = parent ? _componentRepository.GetComponent<Matrix>(_entityRepository, parent->GetRef()) : nullptr;
            const Quaternion* parentRotate = parent ? _hierarchy.GetWorldRotate(parent->GetRef()) : nullptr;
            if (!parentMatrix || !parentRotate || !_hierarchy.HasPose(ref)) {
                broken_.push_back(ref);
                continue;
            }
            Rotate& rotate = *_componentRepository.GetComponent<Rotate>(_entityRepository, ref);
            Matrix& matrix = *_componentRepository.GetComponent<Matrix>(_entityRepository, ref);
            rotate.value   = Quaternion::Normalize(rotate.value);
            matrix.value   = MakeMatrix4x4::Affine(
                _componentRepository.GetComponent<Scale>(_entityRepository, ref)->value,
                rotate.value,
                _componentRepository.GetComponent<Translate>(_entityRepository, ref)->value);
            // 行ベクトル(v * M)規約なので、ローカル変換の後に親の変換を掛ける
            matrix.value *= parentMatrix->value;
            _hierarchy.SetWorldRotate(ref, Quaternion::Normalize(Quaternion::Normalize(*parentRotate) * rotate.value));
        }
    }

    // Scene を通さない削除などで親子が壊れた分
    for (const EntityRef ref : broken_) {
        if (_hierarchy.HasPose(ref)) {
            _hierarchy.ClearParent(ref);
        } else {
            _hierarchy.Remove(ref);
        }
    }
}
