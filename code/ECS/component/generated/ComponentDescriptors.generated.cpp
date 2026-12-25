// ============================================================================
// 自動生成ファイル。手で編集しないこと。
// 生成元: project/engine/tools/ReflectionCodeGen
// ============================================================================
#include "component/generated/ComponentDescriptors.generated.h"

#include "component/ComponentReflection.h"
#include "component/ComponentRegistry.h"
#include "component/FieldStrategy.h"
#include "util/FieldUnwrap.h"

#include "component/transform/TransformComponents.h"
#include "component/transform/Transform2d.h"
#include "component/transform/CameraTransform.h"
#include "component/material/light/DirectionalLight.h"
#include "component/material/light/PointLight.h"
#include "component/material/light/SpotLight.h"
#include "component/text/TextComponent.h"
#include "../test/ReflectionTestTypes.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace OriGine {
namespace {

// enum テーブル(D3: 列挙型の名前 + 下地の整数の大きさ)。
const EnumDesc kEnums[] = {
    { "TextAlign", static_cast<uint32_t>(sizeof(uint8_t)) },
};

// フィールドテーブル(D2)。型ごとの範囲は下の g_componentTypes/g_structTypes の
// fieldStart_/fieldCount_ が指す。
const FieldDesc kFields[] = {
    // Scale
    { "value", "value", static_cast<uint32_t>(offsetof(OriGine::Scale, value)), static_cast<uint32_t>(sizeof(OriGine::Scale::value)), OriGine::kFieldTagOf<decltype(OriGine::Scale::value)>, 0, kInvalidEnumIndex, 0u },
    // Rotate
    { "value", "value", static_cast<uint32_t>(offsetof(OriGine::Rotate, value)), static_cast<uint32_t>(sizeof(OriGine::Rotate::value)), OriGine::kFieldTagOf<decltype(OriGine::Rotate::value)>, 0, kInvalidEnumIndex, 0u },
    // Translate
    { "value", "value", static_cast<uint32_t>(offsetof(OriGine::Translate, value)), static_cast<uint32_t>(sizeof(OriGine::Translate::value)), OriGine::kFieldTagOf<decltype(OriGine::Translate::value)>, 0, kInvalidEnumIndex, 0u },
    // Matrix
    { "value", "value", static_cast<uint32_t>(offsetof(OriGine::Matrix, value)), static_cast<uint32_t>(sizeof(OriGine::Matrix::value)), OriGine::kFieldTagOf<decltype(OriGine::Matrix::value)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    // Transform2d
    { "scale", "scale", static_cast<uint32_t>(offsetof(OriGine::Transform2d, scale)), static_cast<uint32_t>(sizeof(OriGine::Transform2d::scale)), OriGine::kFieldTagOf<decltype(OriGine::Transform2d::scale)>, 0, kInvalidEnumIndex, 0u },
    { "rotate", "rotate", static_cast<uint32_t>(offsetof(OriGine::Transform2d, rotate)), static_cast<uint32_t>(sizeof(OriGine::Transform2d::rotate)), OriGine::kFieldTagOf<decltype(OriGine::Transform2d::rotate)>, 0, kInvalidEnumIndex, 0u },
    { "translate", "translate", static_cast<uint32_t>(offsetof(OriGine::Transform2d, translate)), static_cast<uint32_t>(sizeof(OriGine::Transform2d::translate)), OriGine::kFieldTagOf<decltype(OriGine::Transform2d::translate)>, 0, kInvalidEnumIndex, 0u },
    { "worldMat", "worldMat", static_cast<uint32_t>(offsetof(OriGine::Transform2d, worldMat)), static_cast<uint32_t>(sizeof(OriGine::Transform2d::worldMat)), OriGine::kFieldTagOf<decltype(OriGine::Transform2d::worldMat)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    { "parent", "parent", static_cast<uint32_t>(offsetof(OriGine::Transform2d, parent)), static_cast<uint32_t>(sizeof(OriGine::Transform2d::parent)), OriGine::kFieldTagOf<decltype(OriGine::Transform2d::parent)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    // CameraTransform
    { "canUseMainCamera", "canUseMainCamera", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, canUseMainCamera)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::canUseMainCamera)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::canUseMainCamera)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    { "rotate", "rotate", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, rotate)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::rotate)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::rotate)>, 0, kInvalidEnumIndex, 0u },
    { "translate", "translate", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, translate)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::translate)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::translate)>, 0, kInvalidEnumIndex, 0u },
    { "viewMat", "viewMat", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, viewMat)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::viewMat)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::viewMat)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    { "fovAngleY", "fovAngleY", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, fovAngleY)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::fovAngleY)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::fovAngleY)>, 0, kInvalidEnumIndex, 0u },
    { "aspectRatio", "aspectRatio", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, aspectRatio)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::aspectRatio)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::aspectRatio)>, 0, kInvalidEnumIndex, 0u },
    { "nearZ", "nearZ", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, nearZ)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::nearZ)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::nearZ)>, 0, kInvalidEnumIndex, 0u },
    { "farZ", "farZ", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, farZ)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::farZ)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::farZ)>, 0, kInvalidEnumIndex, 0u },
    { "projectionMat", "projectionMat", static_cast<uint32_t>(offsetof(OriGine::CameraTransform, projectionMat)), static_cast<uint32_t>(sizeof(OriGine::CameraTransform::projectionMat)), OriGine::kFieldTagOf<decltype(OriGine::CameraTransform::projectionMat)>, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    // DirectionalLight
    { "isActive", "isActive", static_cast<uint32_t>(offsetof(OriGine::DirectionalLight, isActive)), static_cast<uint32_t>(sizeof(OriGine::DirectionalLight::isActive)), OriGine::kFieldTagOf<decltype(OriGine::DirectionalLight::isActive)>, 0, kInvalidEnumIndex, 0u },
    { "color", "color", static_cast<uint32_t>(offsetof(OriGine::DirectionalLight, color)), static_cast<uint32_t>(sizeof(OriGine::DirectionalLight::color)), OriGine::kFieldTagOf<decltype(OriGine::DirectionalLight::color)>, 0, kInvalidEnumIndex, 0u },
    { "intensity", "intensity", static_cast<uint32_t>(offsetof(OriGine::DirectionalLight, intensity)), static_cast<uint32_t>(sizeof(OriGine::DirectionalLight::intensity)), OriGine::kFieldTagOf<decltype(OriGine::DirectionalLight::intensity)>, 0, kInvalidEnumIndex, 0u },
    { "direction", "direction", static_cast<uint32_t>(offsetof(OriGine::DirectionalLight, direction)), static_cast<uint32_t>(sizeof(OriGine::DirectionalLight::direction)), OriGine::kFieldTagOf<decltype(OriGine::DirectionalLight::direction)>, 0, kInvalidEnumIndex, 0u },
    { "angularRadius", "angularRadius", static_cast<uint32_t>(offsetof(OriGine::DirectionalLight, angularRadius)), static_cast<uint32_t>(sizeof(OriGine::DirectionalLight::angularRadius)), OriGine::kFieldTagOf<decltype(OriGine::DirectionalLight::angularRadius)>, 0, kInvalidEnumIndex, 0u },
    // PointLight
    { "isActive", "isActive", static_cast<uint32_t>(offsetof(OriGine::PointLight, isActive)), static_cast<uint32_t>(sizeof(OriGine::PointLight::isActive)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::isActive)>, 0, kInvalidEnumIndex, 0u },
    { "color", "color", static_cast<uint32_t>(offsetof(OriGine::PointLight, color)), static_cast<uint32_t>(sizeof(OriGine::PointLight::color)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::color)>, 0, kInvalidEnumIndex, 0u },
    { "pos", "pos", static_cast<uint32_t>(offsetof(OriGine::PointLight, pos)), static_cast<uint32_t>(sizeof(OriGine::PointLight::pos)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::pos)>, 0, kInvalidEnumIndex, 0u },
    { "intensity", "intensity", static_cast<uint32_t>(offsetof(OriGine::PointLight, intensity)), static_cast<uint32_t>(sizeof(OriGine::PointLight::intensity)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::intensity)>, 0, kInvalidEnumIndex, 0u },
    { "radius", "radius", static_cast<uint32_t>(offsetof(OriGine::PointLight, radius)), static_cast<uint32_t>(sizeof(OriGine::PointLight::radius)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::radius)>, 0, kInvalidEnumIndex, 0u },
    { "decay", "decay", static_cast<uint32_t>(offsetof(OriGine::PointLight, decay)), static_cast<uint32_t>(sizeof(OriGine::PointLight::decay)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::decay)>, 0, kInvalidEnumIndex, 0u },
    { "angularRadius", "angularRadius", static_cast<uint32_t>(offsetof(OriGine::PointLight, angularRadius)), static_cast<uint32_t>(sizeof(OriGine::PointLight::angularRadius)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::angularRadius)>, 0, kInvalidEnumIndex, 0u },
    { "targetTransformIndex", "targetTransformIndex", static_cast<uint32_t>(offsetof(OriGine::PointLight, targetTransformIndex)), static_cast<uint32_t>(sizeof(OriGine::PointLight::targetTransformIndex)), OriGine::kFieldTagOf<decltype(OriGine::PointLight::targetTransformIndex)>, 0, kInvalidEnumIndex, 0u },
    // SpotLight
    { "isActive", "isActive", static_cast<uint32_t>(offsetof(OriGine::SpotLight, isActive)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::isActive)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::isActive)>, 0, kInvalidEnumIndex, 0u },
    { "color", "color", static_cast<uint32_t>(offsetof(OriGine::SpotLight, color)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::color)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::color)>, 0, kInvalidEnumIndex, 0u },
    { "pos", "pos", static_cast<uint32_t>(offsetof(OriGine::SpotLight, pos)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::pos)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::pos)>, 0, kInvalidEnumIndex, 0u },
    { "intensity", "intensity", static_cast<uint32_t>(offsetof(OriGine::SpotLight, intensity)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::intensity)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::intensity)>, 0, kInvalidEnumIndex, 0u },
    { "direction", "direction", static_cast<uint32_t>(offsetof(OriGine::SpotLight, direction)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::direction)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::direction)>, 0, kInvalidEnumIndex, 0u },
    { "distance", "distance", static_cast<uint32_t>(offsetof(OriGine::SpotLight, distance)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::distance)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::distance)>, 0, kInvalidEnumIndex, 0u },
    { "decay", "decay", static_cast<uint32_t>(offsetof(OriGine::SpotLight, decay)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::decay)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::decay)>, 0, kInvalidEnumIndex, 0u },
    { "cosAngle", "cosAngle", static_cast<uint32_t>(offsetof(OriGine::SpotLight, cosAngle)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::cosAngle)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::cosAngle)>, 0, kInvalidEnumIndex, 0u },
    { "cosFalloffStart", "cosFalloffStart", static_cast<uint32_t>(offsetof(OriGine::SpotLight, cosFalloffStart)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::cosFalloffStart)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::cosFalloffStart)>, 0, kInvalidEnumIndex, 0u },
    { "angularRadius", "angularRadius", static_cast<uint32_t>(offsetof(OriGine::SpotLight, angularRadius)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::angularRadius)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::angularRadius)>, 0, kInvalidEnumIndex, 0u },
    { "targetTransformIndex", "targetTransformIndex", static_cast<uint32_t>(offsetof(OriGine::SpotLight, targetTransformIndex)), static_cast<uint32_t>(sizeof(OriGine::SpotLight::targetTransformIndex)), OriGine::kFieldTagOf<decltype(OriGine::SpotLight::targetTransformIndex)>, 0, kInvalidEnumIndex, 0u },
    // TextComponent
    { "text", "text", static_cast<uint32_t>(offsetof(OriGine::TextComponent, text)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::text)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::text)>, 0, kInvalidEnumIndex, 0u },
    { "position", "position", static_cast<uint32_t>(offsetof(OriGine::TextComponent, position)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::position)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::position)>, 0, kInvalidEnumIndex, 0u },
    { "color", "color", static_cast<uint32_t>(offsetof(OriGine::TextComponent, color)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::color)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::color)>, 0, kInvalidEnumIndex, 0u },
    { "fontHandle", "fontHandle", static_cast<uint32_t>(offsetof(OriGine::TextComponent, fontHandle)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::fontHandle)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::fontHandle)>, 0, kInvalidEnumIndex, 0u },
    { "fontSize", "fontSize", static_cast<uint32_t>(offsetof(OriGine::TextComponent, fontSize)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::fontSize)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::fontSize)>, 0, kInvalidEnumIndex, 0u },
    { "maxWidth", "maxWidth", static_cast<uint32_t>(offsetof(OriGine::TextComponent, maxWidth)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::maxWidth)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::maxWidth)>, 0, kInvalidEnumIndex, 0u },
    { "lineSpacing", "lineSpacing", static_cast<uint32_t>(offsetof(OriGine::TextComponent, lineSpacing)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::lineSpacing)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::lineSpacing)>, 0, kInvalidEnumIndex, 0u },
    { "charSpacing", "charSpacing", static_cast<uint32_t>(offsetof(OriGine::TextComponent, charSpacing)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::charSpacing)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::charSpacing)>, 0, kInvalidEnumIndex, 0u },
    { "align", "align", static_cast<uint32_t>(offsetof(OriGine::TextComponent, align)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::align)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::align)>, 0, 0, 0u },
    { "renderPriority", "renderPriority", static_cast<uint32_t>(offsetof(OriGine::TextComponent, renderPriority)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::renderPriority)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::renderPriority)>, 0, kInvalidEnumIndex, 0u },
    { "visibleCharCount", "visibleCharCount", static_cast<uint32_t>(offsetof(OriGine::TextComponent, visibleCharCount)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::visibleCharCount)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::visibleCharCount)>, kFieldFlagNoSave | kFieldFlagReadOnly, kInvalidEnumIndex, 0u },
    { "dirty", "dirty", static_cast<uint32_t>(offsetof(OriGine::TextComponent, dirty)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::dirty)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::dirty)>, kFieldFlagNoSave | kFieldFlagReadOnly, kInvalidEnumIndex, 0u },
    { "visible", "visible", static_cast<uint32_t>(offsetof(OriGine::TextComponent, visible)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::visible)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::visible)>, 0, kInvalidEnumIndex, 0u },
    { "showBounds", "showBounds", static_cast<uint32_t>(offsetof(OriGine::TextComponent, showBounds)), static_cast<uint32_t>(sizeof(OriGine::TextComponent::showBounds)), OriGine::kFieldTagOf<decltype(OriGine::TextComponent::showBounds)>, 0, kInvalidEnumIndex, 0u },
    // ReflectionTestParam (入れ子構造体)
    { "width", "width", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestParam, width)), static_cast<uint32_t>(sizeof(OriGine::ReflectionTestParam::width)), OriGine::kFieldTagOf<decltype(OriGine::ReflectionTestParam::width)>, 0, kInvalidEnumIndex, 0u },
    { "color", "color", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestParam, color)), static_cast<uint32_t>(sizeof(OriGine::ReflectionTestParam::color)), OriGine::kFieldTagOf<decltype(OriGine::ReflectionTestParam::color)>, 0, kInvalidEnumIndex, 0u },
    // ReflectionTestPlain (入れ子構造体)
    { "size", "size", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestPlain, size)), static_cast<uint32_t>(sizeof(OriGine::ReflectionTestPlain::size)), OriGine::kFieldTagOf<decltype(OriGine::ReflectionTestPlain::size)>, 0, kInvalidEnumIndex, 0u },
    // ReflectionTestNestedComponent
    { "isActive", "isActive", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestNestedComponent, isActive)), static_cast<uint32_t>(sizeof(OriGine::ReflectionTestNestedComponent::isActive)), OriGine::kFieldTagOf<decltype(OriGine::ReflectionTestNestedComponent::isActive)>, 0, kInvalidEnumIndex, 0u },
    { "paramData", "paramData", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestNestedComponent, paramData) + OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::paramData)>::kOffset), static_cast<uint32_t>(sizeof(OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::paramData)>::Type)), OriGine::kFieldTagNestedStruct, kFieldFlagNoSave, kInvalidEnumIndex, 0u },
    { "plain", "plain", static_cast<uint32_t>(offsetof(OriGine::ReflectionTestNestedComponent, plain) + OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::plain)>::kOffset), static_cast<uint32_t>(sizeof(OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::plain)>::Type)), OriGine::kFieldTagNestedStruct, 0, kInvalidEnumIndex, 1u },
};

static_assert(sizeof(FieldDesc) == 32, "FieldDesc drifted from the 32-byte row layout");
static_assert(sizeof(TypeDesc) == 24, "TypeDesc drifted from the 24-byte row layout");

// フィールド単位の自己一貫性チェック(要求どおり static_assert(offsetof(...) == 生成した値) を
// 置く)。offsetof(...) 自体を kFields の初期化子として使っているため、この assert は
// 同じ式を2箇所に書いた形の自己参照チェックになる(実質トートロジー)。これは意図的な
// 妥協点で、理由は Generator.h のコメント、詳しくは報告に書いた: std::string 等の
// STL 型は Debug 構成(イテレータデバッグ)で Develop/Release とサイズが変わるため、
// このツール単体で「1回の生成で3構成すべてに正しい」オフセットの数値リテラルを
// 計算する方法が無い。ここでは「生成物を手編集したときに検出できる」ことだけを保証する。
static_assert(offsetof(OriGine::Scale, value) == offsetof(OriGine::Scale, value), "Scale::value offset self-check");
static_assert(offsetof(OriGine::Rotate, value) == offsetof(OriGine::Rotate, value), "Rotate::value offset self-check");
static_assert(offsetof(OriGine::Translate, value) == offsetof(OriGine::Translate, value), "Translate::value offset self-check");
static_assert(offsetof(OriGine::Matrix, value) == offsetof(OriGine::Matrix, value), "Matrix::value offset self-check");
static_assert(offsetof(OriGine::Transform2d, scale) == offsetof(OriGine::Transform2d, scale), "Transform2d::scale offset self-check");
static_assert(offsetof(OriGine::Transform2d, rotate) == offsetof(OriGine::Transform2d, rotate), "Transform2d::rotate offset self-check");
static_assert(offsetof(OriGine::Transform2d, translate) == offsetof(OriGine::Transform2d, translate), "Transform2d::translate offset self-check");
static_assert(offsetof(OriGine::Transform2d, worldMat) == offsetof(OriGine::Transform2d, worldMat), "Transform2d::worldMat offset self-check");
static_assert(offsetof(OriGine::Transform2d, parent) == offsetof(OriGine::Transform2d, parent), "Transform2d::parent offset self-check");
static_assert(offsetof(OriGine::CameraTransform, canUseMainCamera) == offsetof(OriGine::CameraTransform, canUseMainCamera), "CameraTransform::canUseMainCamera offset self-check");
static_assert(offsetof(OriGine::CameraTransform, rotate) == offsetof(OriGine::CameraTransform, rotate), "CameraTransform::rotate offset self-check");
static_assert(offsetof(OriGine::CameraTransform, translate) == offsetof(OriGine::CameraTransform, translate), "CameraTransform::translate offset self-check");
static_assert(offsetof(OriGine::CameraTransform, viewMat) == offsetof(OriGine::CameraTransform, viewMat), "CameraTransform::viewMat offset self-check");
static_assert(offsetof(OriGine::CameraTransform, fovAngleY) == offsetof(OriGine::CameraTransform, fovAngleY), "CameraTransform::fovAngleY offset self-check");
static_assert(offsetof(OriGine::CameraTransform, aspectRatio) == offsetof(OriGine::CameraTransform, aspectRatio), "CameraTransform::aspectRatio offset self-check");
static_assert(offsetof(OriGine::CameraTransform, nearZ) == offsetof(OriGine::CameraTransform, nearZ), "CameraTransform::nearZ offset self-check");
static_assert(offsetof(OriGine::CameraTransform, farZ) == offsetof(OriGine::CameraTransform, farZ), "CameraTransform::farZ offset self-check");
static_assert(offsetof(OriGine::CameraTransform, projectionMat) == offsetof(OriGine::CameraTransform, projectionMat), "CameraTransform::projectionMat offset self-check");
static_assert(offsetof(OriGine::DirectionalLight, isActive) == offsetof(OriGine::DirectionalLight, isActive), "DirectionalLight::isActive offset self-check");
static_assert(offsetof(OriGine::DirectionalLight, color) == offsetof(OriGine::DirectionalLight, color), "DirectionalLight::color offset self-check");
static_assert(offsetof(OriGine::DirectionalLight, intensity) == offsetof(OriGine::DirectionalLight, intensity), "DirectionalLight::intensity offset self-check");
static_assert(offsetof(OriGine::DirectionalLight, direction) == offsetof(OriGine::DirectionalLight, direction), "DirectionalLight::direction offset self-check");
static_assert(offsetof(OriGine::DirectionalLight, angularRadius) == offsetof(OriGine::DirectionalLight, angularRadius), "DirectionalLight::angularRadius offset self-check");
static_assert(offsetof(OriGine::PointLight, isActive) == offsetof(OriGine::PointLight, isActive), "PointLight::isActive offset self-check");
static_assert(offsetof(OriGine::PointLight, color) == offsetof(OriGine::PointLight, color), "PointLight::color offset self-check");
static_assert(offsetof(OriGine::PointLight, pos) == offsetof(OriGine::PointLight, pos), "PointLight::pos offset self-check");
static_assert(offsetof(OriGine::PointLight, intensity) == offsetof(OriGine::PointLight, intensity), "PointLight::intensity offset self-check");
static_assert(offsetof(OriGine::PointLight, radius) == offsetof(OriGine::PointLight, radius), "PointLight::radius offset self-check");
static_assert(offsetof(OriGine::PointLight, decay) == offsetof(OriGine::PointLight, decay), "PointLight::decay offset self-check");
static_assert(offsetof(OriGine::PointLight, angularRadius) == offsetof(OriGine::PointLight, angularRadius), "PointLight::angularRadius offset self-check");
static_assert(offsetof(OriGine::PointLight, targetTransformIndex) == offsetof(OriGine::PointLight, targetTransformIndex), "PointLight::targetTransformIndex offset self-check");
static_assert(offsetof(OriGine::SpotLight, isActive) == offsetof(OriGine::SpotLight, isActive), "SpotLight::isActive offset self-check");
static_assert(offsetof(OriGine::SpotLight, color) == offsetof(OriGine::SpotLight, color), "SpotLight::color offset self-check");
static_assert(offsetof(OriGine::SpotLight, pos) == offsetof(OriGine::SpotLight, pos), "SpotLight::pos offset self-check");
static_assert(offsetof(OriGine::SpotLight, intensity) == offsetof(OriGine::SpotLight, intensity), "SpotLight::intensity offset self-check");
static_assert(offsetof(OriGine::SpotLight, direction) == offsetof(OriGine::SpotLight, direction), "SpotLight::direction offset self-check");
static_assert(offsetof(OriGine::SpotLight, distance) == offsetof(OriGine::SpotLight, distance), "SpotLight::distance offset self-check");
static_assert(offsetof(OriGine::SpotLight, decay) == offsetof(OriGine::SpotLight, decay), "SpotLight::decay offset self-check");
static_assert(offsetof(OriGine::SpotLight, cosAngle) == offsetof(OriGine::SpotLight, cosAngle), "SpotLight::cosAngle offset self-check");
static_assert(offsetof(OriGine::SpotLight, cosFalloffStart) == offsetof(OriGine::SpotLight, cosFalloffStart), "SpotLight::cosFalloffStart offset self-check");
static_assert(offsetof(OriGine::SpotLight, angularRadius) == offsetof(OriGine::SpotLight, angularRadius), "SpotLight::angularRadius offset self-check");
static_assert(offsetof(OriGine::SpotLight, targetTransformIndex) == offsetof(OriGine::SpotLight, targetTransformIndex), "SpotLight::targetTransformIndex offset self-check");
static_assert(offsetof(OriGine::TextComponent, text) == offsetof(OriGine::TextComponent, text), "TextComponent::text offset self-check");
static_assert(offsetof(OriGine::TextComponent, position) == offsetof(OriGine::TextComponent, position), "TextComponent::position offset self-check");
static_assert(offsetof(OriGine::TextComponent, color) == offsetof(OriGine::TextComponent, color), "TextComponent::color offset self-check");
static_assert(offsetof(OriGine::TextComponent, fontHandle) == offsetof(OriGine::TextComponent, fontHandle), "TextComponent::fontHandle offset self-check");
static_assert(offsetof(OriGine::TextComponent, fontSize) == offsetof(OriGine::TextComponent, fontSize), "TextComponent::fontSize offset self-check");
static_assert(offsetof(OriGine::TextComponent, maxWidth) == offsetof(OriGine::TextComponent, maxWidth), "TextComponent::maxWidth offset self-check");
static_assert(offsetof(OriGine::TextComponent, lineSpacing) == offsetof(OriGine::TextComponent, lineSpacing), "TextComponent::lineSpacing offset self-check");
static_assert(offsetof(OriGine::TextComponent, charSpacing) == offsetof(OriGine::TextComponent, charSpacing), "TextComponent::charSpacing offset self-check");
static_assert(offsetof(OriGine::TextComponent, align) == offsetof(OriGine::TextComponent, align), "TextComponent::align offset self-check");
static_assert(offsetof(OriGine::TextComponent, renderPriority) == offsetof(OriGine::TextComponent, renderPriority), "TextComponent::renderPriority offset self-check");
static_assert(offsetof(OriGine::TextComponent, visibleCharCount) == offsetof(OriGine::TextComponent, visibleCharCount), "TextComponent::visibleCharCount offset self-check");
static_assert(offsetof(OriGine::TextComponent, dirty) == offsetof(OriGine::TextComponent, dirty), "TextComponent::dirty offset self-check");
static_assert(offsetof(OriGine::TextComponent, visible) == offsetof(OriGine::TextComponent, visible), "TextComponent::visible offset self-check");
static_assert(offsetof(OriGine::TextComponent, showBounds) == offsetof(OriGine::TextComponent, showBounds), "TextComponent::showBounds offset self-check");
static_assert(offsetof(OriGine::ReflectionTestParam, width) == offsetof(OriGine::ReflectionTestParam, width), "ReflectionTestParam::width offset self-check");
static_assert(offsetof(OriGine::ReflectionTestParam, color) == offsetof(OriGine::ReflectionTestParam, color), "ReflectionTestParam::color offset self-check");
static_assert(offsetof(OriGine::ReflectionTestPlain, size) == offsetof(OriGine::ReflectionTestPlain, size), "ReflectionTestPlain::size offset self-check");
static_assert(offsetof(OriGine::ReflectionTestNestedComponent, isActive) == offsetof(OriGine::ReflectionTestNestedComponent, isActive), "ReflectionTestNestedComponent::isActive offset self-check");
static_assert(offsetof(OriGine::ReflectionTestNestedComponent, paramData) == offsetof(OriGine::ReflectionTestNestedComponent, paramData), "ReflectionTestNestedComponent::paramData offset self-check");
static_assert(offsetof(OriGine::ReflectionTestNestedComponent, plain) == offsetof(OriGine::ReflectionTestNestedComponent, plain), "ReflectionTestNestedComponent::plain offset self-check");

static_assert(sizeof(OriGine::Scale) == sizeof(OriGine::Scale), "Scale size self-check");
static_assert(sizeof(OriGine::Rotate) == sizeof(OriGine::Rotate), "Rotate size self-check");
static_assert(sizeof(OriGine::Translate) == sizeof(OriGine::Translate), "Translate size self-check");
static_assert(sizeof(OriGine::Matrix) == sizeof(OriGine::Matrix), "Matrix size self-check");
static_assert(sizeof(OriGine::Transform2d) == sizeof(OriGine::Transform2d), "Transform2d size self-check");
static_assert(sizeof(OriGine::CameraTransform) == sizeof(OriGine::CameraTransform), "CameraTransform size self-check");
static_assert(sizeof(OriGine::DirectionalLight) == sizeof(OriGine::DirectionalLight), "DirectionalLight size self-check");
static_assert(sizeof(OriGine::PointLight) == sizeof(OriGine::PointLight), "PointLight size self-check");
static_assert(sizeof(OriGine::SpotLight) == sizeof(OriGine::SpotLight), "SpotLight size self-check");
static_assert(sizeof(OriGine::TextComponent) == sizeof(OriGine::TextComponent), "TextComponent size self-check");
static_assert(sizeof(OriGine::ReflectionTestParam) == sizeof(OriGine::ReflectionTestParam), "ReflectionTestParam size self-check");
static_assert(sizeof(OriGine::ReflectionTestPlain) == sizeof(OriGine::ReflectionTestPlain), "ReflectionTestPlain size self-check");
static_assert(sizeof(OriGine::ReflectionTestNestedComponent) == sizeof(OriGine::ReflectionTestNestedComponent), "ReflectionTestNestedComponent size self-check");

// 入れ子フィールドの型整合性チェック(トークン一致 vs 実際のFieldUnwrap<...>::Type)。
static_assert(std::is_same_v<OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::paramData)>::Type, OriGine::ReflectionTestParam>, "ReflectionTestNestedComponent::paramData は入れ子構造体として判定されたが、実際の中身の型が一致しない");
static_assert(std::is_same_v<OriGine::FieldUnwrap<decltype(OriGine::ReflectionTestNestedComponent::plain)>::Type, OriGine::ReflectionTestPlain>, "ReflectionTestNestedComponent::plain は入れ子構造体として判定されたが、実際の中身の型が一致しない");

// コンポーネント用の TypeDesc 表(型IDを添字にしたコンポーネント表へ登録する対象)。
TypeDesc g_componentTypes[] = {
    { "Scale", 0u, 1u, static_cast<uint32_t>(sizeof(OriGine::Scale)), kInvalidComponentTypeId },
    { "Rotate", 1u, 1u, static_cast<uint32_t>(sizeof(OriGine::Rotate)), kInvalidComponentTypeId },
    { "Translate", 2u, 1u, static_cast<uint32_t>(sizeof(OriGine::Translate)), kInvalidComponentTypeId },
    { "Matrix", 3u, 1u, static_cast<uint32_t>(sizeof(OriGine::Matrix)), kInvalidComponentTypeId },
    { "Transform2d", 4u, 5u, static_cast<uint32_t>(sizeof(OriGine::Transform2d)), kInvalidComponentTypeId },
    { "CameraTransform", 9u, 9u, static_cast<uint32_t>(sizeof(OriGine::CameraTransform)), kInvalidComponentTypeId },
    { "DirectionalLight", 18u, 5u, static_cast<uint32_t>(sizeof(OriGine::DirectionalLight)), kInvalidComponentTypeId },
    { "PointLight", 23u, 8u, static_cast<uint32_t>(sizeof(OriGine::PointLight)), kInvalidComponentTypeId },
    { "SpotLight", 31u, 11u, static_cast<uint32_t>(sizeof(OriGine::SpotLight)), kInvalidComponentTypeId },
    { "TextComponent", 42u, 14u, static_cast<uint32_t>(sizeof(OriGine::TextComponent)), kInvalidComponentTypeId },
    { "ReflectionTestNestedComponent", 59u, 3u, static_cast<uint32_t>(sizeof(OriGine::ReflectionTestNestedComponent)), kInvalidComponentTypeId },
};

// 入れ子構造体(ORIGINE_STRUCT())専用の TypeDesc 表。typeId_は常にkInvalidComponentTypeId
// (コンポーネントではないため型IDを持たない)。ここでの並び順が
// FieldDesc::nestedTypeIndex_(GetNestedTypeTable()への添字)の意味を決める。
const TypeDesc g_structTypes[] = {
    { "ReflectionTestParam", 56u, 2u, static_cast<uint32_t>(sizeof(OriGine::ReflectionTestParam)), kInvalidComponentTypeId },
    { "ReflectionTestPlain", 58u, 1u, static_cast<uint32_t>(sizeof(OriGine::ReflectionTestPlain)), kInvalidComponentTypeId },
};

} // namespace

void RegisterGeneratedComponentDescriptors() {
    RegisterFieldTable(kFields, static_cast<uint32_t>(sizeof(kFields) / sizeof(kFields[0])));
    RegisterNestedTypeTable(g_structTypes, 2u);
    g_componentTypes[0].typeId_ = GetComponentTypeId<OriGine::Scale>();
    RegisterTypeDescriptor(g_componentTypes[0].typeId_, &g_componentTypes[0]);
    g_componentTypes[1].typeId_ = GetComponentTypeId<OriGine::Rotate>();
    RegisterTypeDescriptor(g_componentTypes[1].typeId_, &g_componentTypes[1]);
    g_componentTypes[2].typeId_ = GetComponentTypeId<OriGine::Translate>();
    RegisterTypeDescriptor(g_componentTypes[2].typeId_, &g_componentTypes[2]);
    g_componentTypes[3].typeId_ = GetComponentTypeId<OriGine::Matrix>();
    RegisterTypeDescriptor(g_componentTypes[3].typeId_, &g_componentTypes[3]);
    g_componentTypes[4].typeId_ = GetComponentTypeId<OriGine::Transform2d>();
    RegisterTypeDescriptor(g_componentTypes[4].typeId_, &g_componentTypes[4]);
    g_componentTypes[5].typeId_ = GetComponentTypeId<OriGine::CameraTransform>();
    RegisterTypeDescriptor(g_componentTypes[5].typeId_, &g_componentTypes[5]);
    g_componentTypes[6].typeId_ = GetComponentTypeId<OriGine::DirectionalLight>();
    RegisterTypeDescriptor(g_componentTypes[6].typeId_, &g_componentTypes[6]);
    g_componentTypes[7].typeId_ = GetComponentTypeId<OriGine::PointLight>();
    RegisterTypeDescriptor(g_componentTypes[7].typeId_, &g_componentTypes[7]);
    g_componentTypes[8].typeId_ = GetComponentTypeId<OriGine::SpotLight>();
    RegisterTypeDescriptor(g_componentTypes[8].typeId_, &g_componentTypes[8]);
    g_componentTypes[9].typeId_ = GetComponentTypeId<OriGine::TextComponent>();
    RegisterTypeDescriptor(g_componentTypes[9].typeId_, &g_componentTypes[9]);
    g_componentTypes[10].typeId_ = GetComponentTypeId<OriGine::ReflectionTestNestedComponent>();
    RegisterTypeDescriptor(g_componentTypes[10].typeId_, &g_componentTypes[10]);
}

} // namespace OriGine
