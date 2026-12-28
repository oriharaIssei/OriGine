#pragma once

/// stl
#include <cstdint>
#include <vector>

namespace OriGine {

/// <summary>段を切り替える境目の幅。境目の上で見ている間、毎フレーム行き来してちらつくのを防ぐ</summary>
inline constexpr float kLodHysteresis = 0.1f;

/// <summary>
/// 画面上の大きさから、使う LOD の段を決める(0 が一番細かい)
/// </summary>
/// <param name="_size">画面の高さに対する直径の割合(視錐台の Frustum::ProjectedSize)</param>
/// <param name="_current">前のフレームの段</param>
/// <param name="_switchSizes">[i] を下回ったら段 i から i+1 へ移る。大きい順。空なら常に 0</param>
inline uint32_t SelectLod(float _size, uint32_t _current, const std::vector<float>& _switchSizes) {
    const uint32_t last = static_cast<uint32_t>(_switchSizes.size());
    uint32_t lod        = _current < last ? _current : last;
    while (lod < last && _size < _switchSizes[lod] * (1.f - kLodHysteresis)) {
        ++lod;
    }
    while (lod > 0 && _size > _switchSizes[lod - 1] * (1.f + kLodHysteresis)) {
        --lod;
    }
    return lod;
}

} // namespace OriGine
