#pragma once

/// stl
#include <cstdint>
#include <bitset>

namespace OriGine {

/// <summary>
/// 同時に存在できるコンポーネント型の上限.
/// ComponentMask の幅と、型IDを添字にする固定長の表(ComponentReflection の g_typeDescriptors,
/// ComponentRepository の componentArrays_)の要素数を同時に決めている.
/// </summary>
inline constexpr uint32_t kMaxComponentTypes = 256;

/// <summary>
/// 型ID. 「型1つを指す密な連番」であって集合ではない.
/// 添字として使う表が複数あるため(上記)、ここは整数のままにしてある.
/// </summary>
using ComponentTypeId = uint32_t;

/// <summary>
/// 「どのコンポーネント型が含まれているか」の集合. Archetype の同一性判定とクエリの突き合わせに使う.
/// uint64_t 1本では kMaxComponentTypes = 256 を表せないため std::bitset にした
/// (64 だった頃に想定していた移行先そのもの). ビット位置が ComponentTypeId と一致する.
/// </summary>
using ComponentMask = std::bitset<kMaxComponentTypes>;

/// <summary>まだ採番されていない型IDを表す番兵. 添字として密に 0 から使うため、無効値は上限側に置く</summary>
inline constexpr ComponentTypeId kInvalidComponentTypeId = 0xFFFFFFFFu;

/// <summary>
/// コンポーネント型ごとの型IDの置き場所.
///
/// なぜクラステンプレートなのか:
///   static メンバは「そのクラス1つにつき1個」しか実体を持たない。
///   IComponent のような非テンプレートの基底に置くと、派生した全てのコンポーネント型が
///   同じ1個の変数を共有してしまい、「型ごとに一意なID」にならない。
///   クラステンプレートにすれば ComponentTypeIdStorage<Transform> と
///   ComponentTypeIdStorage<SphereCollider> は別のクラスなので、型ごとに1個ずつ実体ができる。
///
/// なぜ inline static の定数初期化なのか:
///   1. 動的初期化子を持たないため、静的ライブラリでリンカに捨てられる心配がない
///      (静的初期化子による自己登録がこのビルドで機能しないのと同じ罠を避けている)。
///   2. 関数ローカル static を「関数呼び出しの戻り値」で初期化すると、MSVC はスレッドセーフ初期化の
///      ガード変数チェックを毎回の呼び出しに挿入する。この値は1フレームに20万回超読まれるため、
///      ガードの無い素のロードで済ませたい。
///
/// 値の意味は「型の identity」であって「どのシーンの何番目か」ではない。
/// だからシーンを作り直しても、配列から要素を消しても、この値は無効化されない。
/// </summary>
template <typename ComponentType>
struct ComponentTypeIdStorage {
    inline static ComponentTypeId id_ = kInvalidComponentTypeId;
};

} // namespace OriGine
