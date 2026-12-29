#include "Impostor.h"

/// microsoft
#include <d3d12.h>

/// stl
#include <array>
#include <filesystem>
#include <numbers>

/// externals
#include <DirectXTex/DirectXTex.h>

/// engine
#include "logger/Logger.h"
#include "model/Model.h"
#include "model/ModelManager.h"

namespace OriGine::Impostor {

namespace {

/// <summary>方位の番号から、モデルから見たカメラの方向と、画面の右方向を求める(左手系: 右 = 上 × 視線)</summary>
void ViewAxes(int _view, Vec3f& _toCamera, Vec3f& _right) {
    const float angle = 2.f * std::numbers::pi_v<float> * static_cast<float>(_view) / kViewCount;
    _toCamera         = {std::sin(angle), 0.f, std::cos(angle)};
    _right            = {-_toCamera[Z], 0.f, _toCamera[X]};
}

/// <summary>CPU で読めるテクスチャ。読めなければ白1画素</summary>
struct CpuTexture {
    DirectX::ScratchImage image;

    explicit CpuTexture(const std::string& _path) {
        DirectX::ScratchImage loaded;
        if (!_path.empty() && SUCCEEDED(DirectX::LoadFromWICFile(std::filesystem::path(_path).wstring().c_str(), DirectX::WIC_FLAGS_IGNORE_SRGB, nullptr, loaded))) {
            if (loaded.GetMetadata().format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                image = std::move(loaded);
            } else {
                DirectX::Convert(*loaded.GetImage(0, 0, 0), DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT, 0.5f, image);
            }
        }
        if (image.GetImageCount() == 0) {
            if (!_path.empty()) {
                LOG_WARN("Impostor: cannot read the texture on the CPU, using white. path : {}", _path);
            }
            image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1);
            std::fill_n(image.GetPixels(), 4, uint8_t(255));
        }
    }

    const uint8_t* Sample(float _u, float _v) const {
        const DirectX::Image& level = *image.GetImage(0, 0, 0);
        auto wrap = [](float _t, size_t _size) {
            const float fraction = _t - std::floor(_t);
            return (std::min)(static_cast<size_t>(fraction * static_cast<float>(_size)), _size - 1);
        };
        return level.pixels + wrap(_v, level.height) * level.rowPitch + wrap(_u, level.width) * 4;
    }
};

} // namespace

Matrix4x4 MakeBillboard(const BoundingSphere& _bounds, const Matrix4x4& _world, const Vec3f& _cameraPos, int& _view) {
    const Vec3f center = _bounds.Transformed(_world).center;
    const Vec3f toCamera(_cameraPos - center);

    Vec3f axes[3];
    float scale[3];
    for (int i = 0; i < 3; ++i) {
        axes[i]  = Vec3f(_world[i][0], _world[i][1], _world[i][2]);
        scale[i] = (std::max)(axes[i].length(), 1e-6f);
        axes[i]  = Vec3f(axes[i] / scale[i]);
    }

    // モデルの上方向は保ったまま、水平方向だけカメラに向ける
    const float localX = toCamera.dot(axes[0]);
    const float localZ = toCamera.dot(axes[2]);
    const float angle  = std::atan2(localX, localZ);
    const int nearest  = static_cast<int>(std::lround(angle * kViewCount / (2.f * std::numbers::pi_v<float>)));
    _view              = (nearest % kViewCount + kViewCount) % kViewCount;

    // 板は選んだ方位ではなく、実際のカメラの方向へ向ける(方位の間でも板が細く見えない)
    const float inverseLength = 1.f / (std::max)(std::sqrt(localX * localX + localZ * localZ), 1e-6f);
    const float s             = localX * inverseLength;
    const float c             = localZ * inverseLength;
    const Vec3f front(axes[0] * s + axes[2] * c);
    const Vec3f right(axes[0] * -c + axes[2] * s);

    const float width  = _bounds.radius * kMargin * (std::max)(scale[0], scale[2]);
    const float height = _bounds.radius * kMargin * scale[1];
    Matrix4x4 result   = MakeMatrix4x4::Identity();
    for (int column = 0; column < 3; ++column) {
        result[0][column] = right[column] * width;
        result[1][column] = axes[1][column] * height;
        result[2][column] = front[column] * width;
        result[3][column] = center[column];
    }
    return result;
}

Matrix4x4 MakeCellUv(int _view) {
    Matrix4x4 result = MakeMatrix4x4::Identity();
    result[0][0]     = 1.f / kViewCount;
    result[3][0]     = static_cast<float>(_view) / kViewCount;
    return result;
}

std::vector<uint8_t> Bake(const ModelMeshData& _model) {
    constexpr int kSuper     = 4; // 1画素を 4x4 に割って描き、輪郭の欠けを減らす
    constexpr int kFine      = kCellSize * kSuper;
    constexpr int kAtlasSize = kCellSize * kViewCount;
    std::vector<uint8_t> atlas(size_t(kAtlasSize) * kCellSize * 4, 0);

    std::vector<CpuTexture> textures;
    for (const TexturedMaterial& material : _model.defaultMaterials) {
        textures.emplace_back(material.texturePath);
    }
    const CpuTexture white{""};

    for (int view = 0; view < kViewCount; ++view) {
        Vec3f toCamera, right;
        ViewAxes(view, toCamera, right);
        std::vector<float> depth(size_t(kFine) * kFine, -1e30f);
        std::vector<std::array<uint8_t, 3>> fine(size_t(kFine) * kFine);

        for (size_t part = 0; part < _model.submeshes.size(); ++part) {
            const TextureColorMesh& mesh = *_model.submeshes[part].mesh;
            const CpuTexture& texture    = part < textures.size() ? textures[part] : white;
            for (size_t i = 0; i + 2 < mesh.indexes_.size(); i += 3) {
                float x[3], y[3], z[3];
                const TextureColorVertexData* vertex[3];
                for (int k = 0; k < 3; ++k) {
                    vertex[k] = &mesh.vertexes_[mesh.indexes_[i + k]];
                    const Vec3f pos = Vec3f(vertex[k]->pos[X], vertex[k]->pos[Y], vertex[k]->pos[Z]) * _model.submeshes[part].local;
                    const Vec3f unit(Vec3f(pos - _model.bounds.center) / (_model.bounds.radius * kMargin));
                    x[k] = (unit.dot(right) * 0.5f + 0.5f) * kFine;
                    y[k] = (0.5f - unit[Y] * 0.5f) * kFine;
                    z[k] = unit.dot(toCamera);
                }
                const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
                if (std::fabs(area) < 1e-8f) {
                    continue;
                }
                const int left   = (std::max)(0, static_cast<int>(std::floor((std::min)({x[0], x[1], x[2]}))));
                const int rightX = (std::min)(kFine - 1, static_cast<int>(std::ceil((std::max)({x[0], x[1], x[2]}))));
                const int top    = (std::max)(0, static_cast<int>(std::floor((std::min)({y[0], y[1], y[2]}))));
                const int bottom = (std::min)(kFine - 1, static_cast<int>(std::ceil((std::max)({y[0], y[1], y[2]}))));
                for (int py = top; py <= bottom; ++py) {
                    for (int px = left; px <= rightX; ++px) {
                        const float cx = px + 0.5f, cy = py + 0.5f;
                        float w[3];
                        w[1] = ((cx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (cy - y[0])) / area;
                        w[2] = ((x[1] - x[0]) * (cy - y[0]) - (cx - x[0]) * (y[1] - y[0])) / area;
                        w[0] = 1.f - w[1] - w[2];
                        if (w[0] < 0.f || w[1] < 0.f || w[2] < 0.f) {
                            continue;
                        }
                        const size_t index = size_t(py) * kFine + px;
                        const float near_  = w[0] * z[0] + w[1] * z[1] + w[2] * z[2];
                        if (near_ <= depth[index]) {
                            continue;
                        }
                        float u = 0.f, v = 0.f, color[3] = {};
                        for (int k = 0; k < 3; ++k) {
                            u += w[k] * vertex[k]->texCoord[X];
                            v += w[k] * vertex[k]->texCoord[Y];
                            for (int channel = 0; channel < 3; ++channel) {
                                color[channel] += w[k] * vertex[k]->color[channel];
                            }
                        }
                        const uint8_t* texel = texture.Sample(u, v);
                        if (texel[3] < 128) {
                            continue; // 葉などの抜き
                        }
                        depth[index] = near_;
                        for (int channel = 0; channel < 3; ++channel) {
                            fine[index][channel] = static_cast<uint8_t>((std::min)(texel[channel] * color[channel], 255.f));
                        }
                    }
                }
            }
        }

        // 縮小。輪郭の外にも隣の色をのばしておかないと、拡大縮小のときに縁へ黒がにじむ
        std::vector<bool> filled(size_t(kCellSize) * kCellSize);
        auto pixel = [&](int _x, int _y) { return &atlas[(size_t(_y) * kAtlasSize + view * kCellSize + _x) * 4]; };
        for (int cy = 0; cy < kCellSize; ++cy) {
            for (int cx = 0; cx < kCellSize; ++cx) {
                int count = 0, sum[3] = {};
                for (int s = 0; s < kSuper * kSuper; ++s) {
                    const size_t index = size_t(cy * kSuper + s / kSuper) * kFine + cx * kSuper + s % kSuper;
                    if (depth[index] > -1e29f) {
                        ++count;
                        for (int channel = 0; channel < 3; ++channel) {
                            sum[channel] += fine[index][channel];
                        }
                    }
                }
                if (count > 0) {
                    for (int channel = 0; channel < 3; ++channel) {
                        pixel(cx, cy)[channel] = static_cast<uint8_t>(sum[channel] / count);
                    }
                    pixel(cx, cy)[3]            = count * 2 >= kSuper * kSuper ? 255 : 0;
                    filled[cy * kCellSize + cx] = true;
                }
            }
        }
        for (int pass = 0; pass < kCellSize / 8; ++pass) {
            const std::vector<bool> before = filled;
            for (int cy = 0; cy < kCellSize; ++cy) {
                for (int cx = 0; cx < kCellSize; ++cx) {
                    if (before[cy * kCellSize + cx]) {
                        continue;
                    }
                    int count = 0, sum[3] = {};
                    for (int n = 0; n < 9; ++n) {
                        const int nx = cx + n % 3 - 1, ny = cy + n / 3 - 1;
                        if (nx < 0 || ny < 0 || nx >= kCellSize || ny >= kCellSize || !before[ny * kCellSize + nx]) {
                            continue;
                        }
                        ++count;
                        for (int channel = 0; channel < 3; ++channel) {
                            sum[channel] += pixel(nx, ny)[channel];
                        }
                    }
                    if (count > 0) {
                        for (int channel = 0; channel < 3; ++channel) {
                            pixel(cx, cy)[channel] = static_cast<uint8_t>(sum[channel] / count);
                        }
                        filled[cy * kCellSize + cx] = true;
                    }
                }
            }
        }
    }
    return atlas;
}

bool BakeToFile(const std::string& _modelPath) {
    const std::filesystem::path path(_modelPath);
    const ModelMeshData* model = ModelManager::GetInstance()->GetModelMeshData(path.parent_path().string(), path.filename().string());
    if (!model || model->submeshes.empty() || !model->bounds.IsKnown() || model->bounds.radius <= 0.f) {
        LOG_ERROR("Impostor: failed to load the model. path : {}", _modelPath);
        return false;
    }
    std::vector<uint8_t> pixels = Bake(*model);
    DirectX::Image image{};
    image.width      = size_t(kCellSize) * kViewCount;
    image.height     = kCellSize;
    image.format     = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    image.rowPitch   = image.width * 4;
    image.slicePitch = image.rowPitch * image.height;
    image.pixels     = pixels.data();
    const std::filesystem::path output = path.parent_path() / (path.stem().string() + "_impostor.png");
    const HRESULT hr = DirectX::SaveToWICFile(image, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), output.wstring().c_str());
    if (FAILED(hr)) {
        LOG_ERROR("Impostor: failed to write {}. HRESULT : {:#x}", output.string(), static_cast<uint32_t>(hr));
        return false;
    }
    LOG_INFO("Impostor: wrote {}", output.string());
    return true;
}

bool RunCliBakeIfRequested(const std::vector<std::string>& _commandLines) {
    const std::string prefix = "--bake-impostor=";
    bool requested           = false;
    for (const std::string& argument : _commandLines) {
        if (argument.starts_with(prefix)) {
            BakeToFile(argument.substr(prefix.size()));
            requested = true;
        }
    }
    return requested;
}

} // namespace OriGine::Impostor
