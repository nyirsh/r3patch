# GitLab CI on a self-hosted runner

r3patch's CI (`.gitlab-ci.yml`) runs on your own server rather than GitLab's hosted runners: no
compute minutes, and the images it uses (`nyirsh/vitals-ps3-sdk`, `gcc:14`) stay pulled between
runs. Every job is tagged `r3patch`.

Its jobs only run inside those images, so the runner is a plain Docker executor: unlike
vitals-ps3-sdk's, it doesn't mount the server's Docker socket, and its jobs can't reach the
server's Docker.

The server needs Docker and GitLab Runner. If it already runs vitals-ps3-sdk's runner
(vitals-ps3-sdk's `docs/self-hosted-runner.md`, steps 1 and 3), both are there: skip to step 1
here. Otherwise, install them as that guide says first.

## 1. GitLab: create the runner

In r3patch's project: **Settings > CI/CD > Runners > New project runner**.

- **Tags:** `r3patch`.
- **Run untagged jobs:** off.
- **Protected:** off. Its jobs have no access to the server's Docker, so every branch's pipeline
  can run on it, not only main's.
- **Maximum job timeout:** leave it empty (a build takes a few minutes).

Create it, and copy the token it shows (`glrt-…`); GitLab shows it only once.

## 2. The server: register the runner

A new runner next to vitals-ps3-sdk's, with its own token, and without the socket:

```bash
sudo gitlab-runner register --non-interactive --url https://gitlab.com --token glrt-REPLACE-ME --executor docker --docker-image debian:stable
```

Don't enable vitals-ps3-sdk's runner for this project instead: its jobs get the server's Docker
socket, and r3patch's would too.

Then, in `/etc/gitlab-runner/config.toml`:

- `concurrent`, at the top of the file: the total for every runner in it. Add 2 to what was there
  (r3patch's build and test jobs run side by side), and `limit = 2` in r3patch's own `[[runners]]`
  section.
- Optionally, give this runner's `name` something that tells it apart, e.g. `seed-r3patch`.

```bash
sudo systemctl restart gitlab-runner
```

The runner shows as online (green) in the project's **Settings > CI/CD > Runners**.

## 3. GitLab: the project's settings

- **Settings > CI/CD > Runners:** turn off **Enable instance runners for this project**, so no job
  goes to GitLab's hosted runners.
- **Settings > Repository > Protected branches:** `main` is protected (it is by default). The
  release job runs only for pushes to it.

## 4. The first pipeline

Push to any branch: **Build > Pipelines** shows `build` and `test`. On `main`, `release` follows
once both passed, and publishes the version in `VERSION` if it has no release yet:

- a tag named after it (`1.0`) on that commit;
- a release with `CHANGELOG.md`'s `## 1.0` section as its notes;
- `r3patch-installer.pkg` and `r3patch_kernel.bin`, in the project's package registry and linked
  from the release.

Later pushes to main publish nothing until `VERSION` changes. To release, raise `VERSION`, add its
section to `CHANGELOG.md`, and push both to main.

## 5. GitHub: the mirror and its releases (optional)

GitLab's push mirror (**Settings > Repository > Mirroring repositories**) copies the code and tags
to `github.com/nyirsh/r3patch`, but not the releases. The `release-github` job publishes those:
the same version, notes and files as on GitLab. It runs only when the project has a
`GITHUB_TOKEN` variable:

1. A GitHub fine-grained token (**github.com > Settings > Developer settings > Personal access
   tokens > Fine-grained tokens**) for the repository `nyirsh/r3patch` only, with **Contents:
   Read and write**. The mirror's token has exactly that, so it can be the same one; a separate
   one can be revoked on its own.
2. In GitLab: **Settings > CI/CD > Variables > Add variable**: key `GITHUB_TOKEN`, the token as
   its value, **Masked** and **Protected** on (only `main`'s pipelines see it), **Expand
   variable reference** off.

The job waits up to 10 minutes for the mirror to bring the commit to GitHub, then tags it (unless
the mirrored tag is there already) and publishes the release. A GitHub repository with another name
needs `GITHUB_REPOSITORY` changed in `.gitlab-ci.yml`. When the token expires, the job fails with
GitHub's 401 and the mirror stops too: renew both.

## Keeping it running

- **Disk:** old image layers pile up as `nyirsh/vitals-ps3-sdk:latest` changes. Now and then:

  ```bash
  sudo docker image prune --force --filter until=720h
  ```

- **Back to GitLab's hosted runners:** remove `tags: [r3patch]` from `.gitlab-ci.yml`'s `default`,
  and turn the instance runners back on.
