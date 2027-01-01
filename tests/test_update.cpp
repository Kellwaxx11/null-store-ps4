#include "../src/update_model.h"

#include <cassert>
#include <iostream>

static std::string feed(const std::string& tag, const std::string& assets) {
    return "{\"tag_name\":\"" + tag + "\",\"draft\":false,\"assets\":[" + assets + "]}";
}

static std::string asset(const std::string& name, const std::string& url, const std::string& size) {
    return "{\"name\":\"" + name + "\",\"browser_download_url\":\"" + url + "\",\"size\":" + size + "}";
}

int main() {
    assert(updateBuildNumber("build-357") == 357);
    assert(updateBuildNumber("build-") == 0 && updateBuildNumber("v1.1.0") == 0 && updateBuildNumber("build-12a") == 0);
    assert(updateBuildNumber("build-99999999") == 0 && updateBuildNumber("") == 0);

    // SHA256SUMS.txt: the line for the named file, in text or binary mode; upper-case digits are accepted.
    const std::string hash(64, 'a'), upperHash(64, 'A');
    const std::string sums = hash + "  NULL_store-PS4-01.02.pkg\n" + std::string(64, 'b') + "  other.txt\n";
    std::string hex;
    assert(parseSha256Sums(sums, "NULL_store-PS4-01.02.pkg", hex) && hex == hash);
    assert(parseSha256Sums(hash + " *NULL_store-PS4-01.02.pkg\r\n", "NULL_store-PS4-01.02.pkg", hex) && hex == hash);
    assert(parseSha256Sums(upperHash + "  NULL_store-PS4-01.02.pkg", "NULL_store-PS4-01.02.pkg", hex) && hex == hash);
    assert(!parseSha256Sums(sums, "missing.pkg", hex));
    assert(!parseSha256Sums(sums + hash + "  NULL_store-PS4-01.02.pkg\n", "NULL_store-PS4-01.02.pkg", hex));
    assert(!parseSha256Sums(std::string(63, 'a') + "  NULL_store-PS4-01.02.pkg", "NULL_store-PS4-01.02.pkg", hex));
    assert(!parseSha256Sums(std::string(64, 'g') + "  NULL_store-PS4-01.02.pkg", "NULL_store-PS4-01.02.pkg", hex));
    assert(!parseSha256Sums(hash + " NULL_store-PS4-01.02.pkg", "NULL_store-PS4-01.02.pkg", hex));
    assert(!parseSha256Sums(hash + "  NULL_store-PS4-01.02.pkg.old", "NULL_store-PS4-01.02.pkg", hex));

    const std::string base = updateAssetPrefix();
    const std::string good = asset("NULL_store-PS4-01.02.pkg", base + "build-357/NULL_store-PS4-01.02.pkg", "88014848");
    const std::string sumsAsset = asset("SHA256SUMS.txt", base + "build-357/SHA256SUMS.txt", "91");

    UpdateRelease release;
    std::string error;
    assert(parseUpdateRelease(feed("build-357", sumsAsset + "," + good), release, error));
    assert(release.build == 357 && release.tag == "build-357" && release.bytes == 88014848);
    assert(release.url == base + "build-357/NULL_store-PS4-01.02.pkg" && release.name == "NULL_store-PS4-01.02.pkg");
    assert(release.sumsUrl == base + "build-357/SHA256SUMS.txt");

    // A release must carry a build number, a package and a checksum file, all from this repository's downloads.
    UpdateRelease untouched;
    assert(!parseUpdateRelease("<html>", untouched, error) && !error.empty());
    assert(!parseUpdateRelease("[]", untouched, error));
    assert(!parseUpdateRelease(feed("v1.1.0", sumsAsset + "," + good), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", sumsAsset), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", good), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", sumsAsset + "," + asset("x.pkg", "https://evil.example/x.pkg", "88014848")), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", asset("SHA256SUMS.txt", "https://evil.example/SHA256SUMS.txt", "91") + "," + good), untouched, error));
    assert(!parseUpdateRelease(feed("build-357", sumsAsset + "," + asset("x.pkg", base + "build-357/x.pkg", "12")), untouched, error));
    assert(untouched.build == 0 && untouched.url.empty() && untouched.sumsUrl.empty());

    std::cout << "Update feed: build numbers, checksum lines, package choice and rejection paths passed.\n";
}
