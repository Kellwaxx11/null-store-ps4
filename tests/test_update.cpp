#include "../src/update_model.h"

#include <cassert>
#include <iostream>

static std::string feed(const std::string& tag, const std::string& assets) {
    return "{\"tag_name\":\"" + tag + "\",\"draft\":false,\"assets\":[" + assets + "]}";
}

static std::string asset(const std::string& name, const std::string& url, const std::string& digest, const std::string& size) {
    return "{\"name\":\"" + name + "\",\"browser_download_url\":\"" + url + "\",\"digest\":" + digest + ",\"size\":" + size + "}";
}

int main() {
    assert(updateBuildNumber("build-357") == 357);
    assert(updateBuildNumber("build-") == 0 && updateBuildNumber("v1.1.0") == 0 && updateBuildNumber("build-12a") == 0);
    assert(updateBuildNumber("build-99999999") == 0 && updateBuildNumber("") == 0);

    const std::string base = updateAssetPrefix();
    const std::string hash(64, 'a'), upper = "sha256:" + std::string(64, 'A');
    const std::string good = asset("NULL_store-PS4-01.01.pkg", base + "build-357/NULL_store-PS4-01.01.pkg", "\"" + upper + "\"", "88014848");
    const std::string sums = asset("SHA256SUMS.txt", base + "build-357/SHA256SUMS.txt", "\"sha256:" + hash + "\"", "91");

    UpdateRelease release;
    std::string error;
    assert(parseUpdateRelease(feed("build-357", sums + "," + good), release, error));
    assert(release.build == 357 && release.tag == "build-357" && release.bytes == 88014848);
    assert(release.url == base + "build-357/NULL_store-PS4-01.01.pkg" && release.sha256 == hash);

    // A release must carry a build number and a package this repository published, with its SHA-256.
    UpdateRelease untouched;
    assert(!parseUpdateRelease("<html>", untouched, error) && !error.empty());
    assert(!parseUpdateRelease("[]", untouched, error));
    assert(!parseUpdateRelease(feed("v1.1.0", good), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", sums), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", asset("x.pkg", "https://evil.example/x.pkg", "\"sha256:" + hash + "\"", "88014848")), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", asset("x.pkg", base + "build-357/x.pkg", "null", "88014848")), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", asset("x.pkg", base + "build-357/x.pkg", "\"sha256:" + std::string(64, 'g') + "\"", "88014848")), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", asset("x.pkg", base + "build-357/x.pkg", "\"sha256:" + hash + "\"", "12")), untouched, error));
    assert(untouched.build == 0 && untouched.url.empty());

    std::cout << "Update feed: build numbers, package choice and rejection paths passed.\n";
}
