#pragma once

/// stl
// container
#include <list>
// string
#include <filesystem>
#include <string>
// thread
#include <atomic>
#include <thread>

/// <summary>
/// std::filesystemを自分用にわかりやすくラップしたクラス
/// </summary>
class MyFileSystem {
public:
    /// <summary>
    /// 特定のファイルフォーマットを検索
    /// </summary>
    /// <param name="directory">検索するフォルダーのパス</param>
    /// <param name="extension">fileFormat (.pngとか)</param>
    /// <returns>first = directory, second = fileName </returns>
    static std::list<std::pair<std::string, std::string>> SearchFile(const std::string& directory, const std::string& extension, bool withoutExtensionOutput = true);

    /// <summary>
    /// サブフォルダーを検索
    /// </summary>
    /// <param name="directory"></param>
    /// <returns></returns>
    static std::list<std::string> SearchSubFolder(const std::string& directory);

    /// <summary>
    /// ファイルを作成する
    /// </summary>
    /// <param name="filePath"></param>
    /// <returns></returns>
    static bool CreateMyFile(const std::string& filePath);
    /// <summary>
    /// フォルダーを作成する
    /// </summary>
    /// <param name="directory"></param>
    /// <returns></returns>
    static bool CreateFolder(const std::string& directory);

    /// <summary>
    /// フォルダ選択ダイアログを表示する
    /// </summary>
    /// <param name="defaultDirectory"></param>
    /// <param name="outPath"></param>
    static void SelectFolderDialog(const std::string& defaultDirectory, std::string& outPath);
    /// <summary>
    /// ファイル選択ダイアログを表示する
    /// </summary>
    /// <param name="defaultDirectory"></param>
    /// <param name="fileDirectory"></param>
    /// <param name="filename"></param>
    /// <param name="extensions"></param>
    /// <param name="withoutExtensionOutput"></param>
    /// <returns></returns>
    static bool SelectFileDialog(
        const std::string& defaultDirectory, std::string& fileDirectory, std::string& filename, const std::vector<std::string>& extensions, bool withoutExtensionOutput = false);

    /// <summary>
    /// 空のフォルダーを削除する
    /// </summary>
    /// <param name="directory"></param>
    /// <returns></returns>
    static bool RemoveEmptyFolder(const std::string& directory);
    /// <summary>
    /// フォルダーを削除する
    /// </summary>
    /// <param name="path"></param>
    /// <returns></returns>
    static std::uintmax_t DeleteFolder(const std::string& path);
    /// <summary>
    /// ファイルを削除する
    /// </summary>
    /// <param name="filePath"></param>
    /// <returns></returns>
    static std::uintmax_t DeleteMyFile(const std::string& filePath);
};

using myfs = MyFileSystem;
using myFs = MyFileSystem;

/// <summary>
/// ポーリングによる ファイル監視クラス
/// </summary>
class FileWatcher {
public:
    FileWatcher(const std::string& filePath, int32_t intervalMs = 1000);
    ~FileWatcher();

    /// <summary>
    /// 監視を開始する
    /// </summary>
    void Start();
    /// <summary>
    /// 監視を停止する
    /// </summary>
    void Stop();

private:
    /// <summary>
    /// 監視処理ループ
    /// </summary>
    void watchLoop();

private:
    std::string filePath_;
    int32_t intervalMs_;
    std::atomic<bool> isChanged_ = false;
    std::atomic<bool> isRunning_ = false;
    std::atomic<bool> retry_     = false; // 次の確認で、更新時刻が同じでも変更として扱う
    std::thread watcherThread_;
    std::filesystem::file_time_type lastWriteTime_;

public:
    /// <summary>
    /// 監視対象ファイルパスを取得
    /// </summary>
    const std::string& GetFilePath() const { return filePath_; }
    /// <summary>
    /// 監視対象ファイルパスを設定
    /// </summary>
    /// <param name="filePath">ファイルパス</param>
    void SetFilePath(const std::string& filePath) {
        filePath_ = filePath;
        // まだ無いファイル(存在しないシーンへの切り替え等)でも例外にしない
        std::error_code error;
        lastWriteTime_ = std::filesystem::last_write_time(filePath_, error);
        // 前のファイルの変更を、次のファイルの変更として扱わない
        isChanged_ = false;
        retry_     = false;
    }
    /// <summary>
    /// 変更を取り込めなかった(書き込み途中など)ときに呼ぶ。次の確認でもう一度 isChanged() が true になる
    /// </summary>
    void Retry() { retry_ = true; }
    /// <summary>
    /// ファイルが更新されたか確認し、フラグをリセットする
    /// </summary>
    /// <returns>更新されていればtrue</returns>
    bool isChanged() {
        bool changed = isChanged_;
        if (changed) {
            isChanged_ = false; // 一度チェックしたらフラグをリセット
        }
        return changed;
    }
};
