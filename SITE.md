# Aster12 on GitHub Pages

The site source is in `site/`. It is plain HTML and CSS with local assets and no service or tracking script. The site source (HTML, CSS, SVG icon and website build helper) is offered under BSD-3-Clause in [site/LICENSE](site/LICENSE). Screenshots document Aster itself and are not a relicensing of any depicted software. Existing Aster OS source remains under its existing [GPL-2.0-only terms](LICENSE); see [THIRD-PARTY.md](THIRD-PARTY.md) for dependency notices.

## Check locally

```sh
python3 tests/test_site.py
python3 tools/build_site.py --output _site
python3 -m http.server 8000 --bind 127.0.0.1 --directory _site
```

Open `http://localhost:8000`. A build without the deployment URL is marked noindex and contains no guessed canonical link.

## Publish the site

1. Upload the repository contents, including the hidden `.github/workflows/pages.yml` file, to your GitHub repository. Keep the root OS license and separate site license intact.
2. In **Settings → Pages**, select **GitHub Actions** under **Build and deployment**. See [GitHub's workflow guide](https://docs.github.com/en/pages/getting-started-with-github-pages/using-custom-workflows-with-github-pages).
3. On the default branch, open **Actions → Publish Aster12 project site → Run workflow**. You can also deploy automatically by changing the site or its build workflow on `main`. The workflow uploads only `_site/`, not the source tree, firmware, disks or test evidence directories.
4. After the workflow succeeds, use the deployed URL from the `github-pages` job and keep HTTPS enabled. The builder uses the configured Pages URL for the canonical link, Open Graph card and sitemap. A host-root deployment also gets robots.txt; a project path does not claim control of the host's robots file.

The page has descriptive titles, image descriptions, an answerable feature/limitations section and software-source structured data. It includes an optional `llms.txt` summary for readers and tools; Google does not use it for ranking. These are discoverability aids, not indexing, rankings, or AI citation guarantees. Submit the deployed sitemap in Search Console if you control the property; verify on the live URL only after publishing.
