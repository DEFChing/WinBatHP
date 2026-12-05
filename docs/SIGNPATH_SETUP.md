# Code signing with SignPath Foundation: setup checklist

SignPath Foundation signs open-source releases for free. The certificate is
issued to SignPath Foundation, so Windows shows **SignPath Foundation** as the
publisher. Their full conditions are at <https://signpath.org/terms>.

## 1. Get the repository ready

- [ ] Create a **public** GitHub repository named `WinBatHP` and push this code.
- [ ] Replace every `<owner>` placeholder in `README.md` with your GitHub username.
- [ ] Turn on multi-factor authentication for your GitHub account
      (required for every team member).
- [ ] In the repository's security settings, turn on **Private vulnerability
      reporting** (used by `SECURITY.md`).
- [ ] Optional but recommended: pin the actions in
      `.github/workflows/build.yml` to full commit SHAs.

## 2. Publish a first, unsigned release

SignPath only accepts projects that are already released in the form to be
signed.

- [ ] Make sure `VERSION` says `0.1.0`.
- [ ] `git tag v0.1.0` and `git push origin v0.1.0`.
- [ ] Wait for the **Build** workflow. It creates a **draft** release with the
      installer, both exes and `SHA256SUMS.txt`.
- [ ] Test the installer and uninstaller on your laptop, then publish the draft.

## 3. Apply

- [ ] Apply at <https://signpath.org> (the *Apply* link) with the repository URL.
- [ ] The README already has the required **Code signing policy** section
      (team roles, what gets signed) and **Privacy policy** section.

## 4. After approval

SignPath gives you an **organization ID**, a **project slug** and a
**signing policy slug**.

In SignPath:

- [ ] Turn on multi-factor authentication for your SignPath account.
- [ ] Make sure the **GitHub.com trusted build system** is added to your
      organization and linked to the WinBatHP project.
- [ ] Create an API token for a user with *submitter* permission on the project.

In GitHub (repository → Settings → Secrets and variables → Actions):

- [ ] Secret `SIGNPATH_API_TOKEN`: the API token. **Never paste it into chats,
      issues or commits.**
- [ ] Variable `SIGNPATH_ORGANIZATION_ID`
- [ ] Variable `SIGNPATH_PROJECT_SLUG`
- [ ] Variable `SIGNPATH_SIGNING_POLICY_SLUG`

## 5. Wire signing into the workflow

This step depends on your SignPath project's settings, so it's done after
approval. The plan:

1. Build both exes (as now).
2. Sign the two exes in one SignPath request.
3. Have Inno Setup produce its uninstaller (`SignedUninstaller=yes`) and sign it.
4. Compile the installer with the signed exes and signed uninstaller.
5. Sign the installer.
6. Attest and create the draft release (as now).

Every signing request needs your manual approval in SignPath, so a release
will involve more than one approval.

Each signing step uses SignPath's official GitHub action. Its required
inputs, per <https://docs.signpath.io/trusted-build-systems/github>:

```yaml
- name: Upload unsigned files
  id: upload-unsigned
  uses: actions/upload-artifact@v4
  with:
    name: unsigned-exes
    path: dist/WinBatHP-*.exe

- name: Sign with SignPath
  uses: signpath/github-action-submit-signing-request@v3
  with:
    api-token: ${{ secrets.SIGNPATH_API_TOKEN }}
    organization-id: ${{ vars.SIGNPATH_ORGANIZATION_ID }}
    project-slug: ${{ vars.SIGNPATH_PROJECT_SLUG }}
    signing-policy-slug: ${{ vars.SIGNPATH_SIGNING_POLICY_SLUG }}
    github-artifact-id: ${{ steps.upload-unsigned.outputs.artifact-id }}
    wait-for-completion: true
    output-artifact-directory: signed
```

All jobs leading up to a signing request must run on GitHub-hosted runners,
which the workflow already does.
