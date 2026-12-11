# Maintainers

`MAINTAINERS.yml` at the top of the repository splits the tree into areas and
names the people looking after each one:

```yaml
Area name:
  status: maintained
  maintainers:
    - login-a
  collaborators:
    - login-b
  files:
    - dir/
    - other/**/*name*
  files-exclude:
    - dir/excluded/
```

- `status`: `maintained`, `odd-fixes` (changes are reviewed when time allows)
  or `orphaned` (nobody looks after the area).
- `maintainers`: GitHub logins responsible for the area. They review its pull
  requests.
- `collaborators`: GitHub logins who know the area and are asked to review,
  without being responsible for it.
- `files`: globs selecting the area's files. `*` and `?` stay within a path
  component, `**` crosses them, and a trailing `/` matches a directory and
  everything below it.
- `files-exclude`: globs removed from `files`.

Areas overlap: a file belongs to every area matching it. A broad area covers
a whole directory and its maintainers look after all of it; a narrower area
covering some of its files names who looks after those in particular.

## Who looks after a file

```shell
tools/maintainers.py path FILE...
```

lists the areas covering the given paths and their people, most relevant first.

## Changing areas

Every tracked file is covered by at least one area, every glob matches at
least one file, and areas and globs are sorted alphabetically: CI runs
`tools/maintainers.py check` on each pull request. A pull request adding a
directory outside every area adds it to `MAINTAINERS.yml` too.

To become a maintainer or collaborator of an area, open a pull request adding
yourself, after contributing to it for a while. Maintainers and collaborators
need access to the repository.
