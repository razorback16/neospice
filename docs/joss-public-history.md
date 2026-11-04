# Public-history evidence for JOSS

Rechecked November 3, 2026, with the authenticated GitHub REST API (`gh api`)
and `git` against `origin` (`git@github.com:razorback16/neospice.git`).

The JOSS gate: the repository must have been public for **more than six months
before submission, with active development spanning that period**. JOSS checks
commit distribution automatically. See the
[requirements checklist](joss-requirements-checklist.md).

## Author statement

On 2026-11-04 the author stated that the repository has been public since
GitHub created it (2026-04-18 17:59:37 UTC). Development before that was
local; the first local commit is dated April 15. The third-party records below
are consistent with this statement but establish public visibility only from
2026-05-02 23:03 UTC.

## Repository facts

These are third-party records. They are not author statements. The
September 11 capture is kept in the
[metadata evidence](evidence/joss/2026-09-11-public-history.json).

| Fact | Source (captured November 3) | What it establishes |
|---|---|---|
| GitHub created the repository at **2026-04-18 17:59:37 UTC** (repository id 1214537937). | `GET /repos/razorback16/neospice`, `created_at` | The repository could not be public on GitHub before this time. |
| It is currently `"private": false`, `"visibility": "public"`, not archived. The last push was 2026-10-15 20:38 UTC. | Same response | Public on November 3. |
| The earliest current star is from **`traderjob-hub`** at **2026-05-02 23:03:11 UTC**, followed by 2026-05-03 02:02 and 2026-05-03 10:14 (other accounts). There are 32 stars, the last on 2026-10-06. | `GET /repos/.../stargazers` with `Accept: application/vnd.github.star+json` | `razorback16` is the only collaborator, so a third-party star means the repository was publicly visible then. |
| GitHub erases stars and watchers when a repository is made private. | [GitHub docs, "Setting repository visibility"](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/managing-repository-settings/setting-repository-visibility) | The May 2 star still exists, so the repository has **not been made private since 2026-05-02 23:03 UTC**. |
| One public fork, `feiyunwill/neospice`, created 2026-08-27 05:05 UTC and still attached. | `GET /repos/.../forks`; `network_count: 1` | Consistent with continuous public visibility. |
| Tags `v0.1.0` (commit `8cf4258`, committed 2026-06-17) and `v0.2.0` (annotated tag `ea107d0`, tagged 2026-10-06, commit `37aca71`). Both commits are on `origin/main`. There are no GitHub release objects. | `git ls-remote --tags origin`; `GET /repos/.../tags`; `GET /repos/.../releases` (empty) | Release tagging. |
| PyPI: 0.1.0 uploads from 2026-06-17 00:13 UTC; 0.2.0 uploads 2026-10-06 22:38 UTC (sdist and wheels). | <https://pypi.org/pypi/neospice/json> | Package releases linked to the repository. |
| 0 issues and 0 pull requests, open or closed. Contributors: `razorback16` (678), `claude` (5). | `GET /repos/.../issues?state=all`, `/pulls?state=all`, search API, `/contributors` | No public issue or PR activity. |
| The user-events feed (90-day window, from 2026-10-05) has no `PublicEvent` for neospice. Its only `PublicEvent` (2026-10-16) is for a different repository. | `GET /users/razorback16/events` | Nothing within the window. The feed cannot show an April or May visibility change. |
| The Wayback Machine has no capture of `github.com/razorback16/neospice*`. | CDX API, empty result | No independent earlier observation. |

## Commit-history facts

These come from `git log origin/main` (683 commits, head `b394d70`). Commit
timestamps are recorded by the author's machine. GitHub does not expose push
times older than 90 days. Treat the dates as claims recorded in the repository,
not as proof of when work was published.

| Month (committer date) | Commits | Source lines inserted (`src`, `include`, `python`, `cli`; no merges) |
|---|---:|---:|
| 2026-04 (from April 15) | 455 | 213,659 |
| 2026-05 | 114 | 14,173 |
| 2026-06 | 44 | 10,797 |
| 2026-07 | 0 | 0 |
| 2026-08 | 12 | 1,981 |
| 2026-09 | 27 | 1,723 |
| 2026-10 (to October 15 on `origin/main`) | 31 | 2,079 |

- The first commit is `1297555`, dated 2026-04-15 22:02 −0700, which is
  2026-04-16 05:02 UTC.
- 119 commits predate GitHub's repository creation. Those commits were
  necessarily private when they were made. 459 commits predate the first
  public evidence on May 2.
- The longest gaps are 48 days (June 19 to August 7) and 41 days (August 7
  to September 17).
- Commits fall on 43 distinct days.
- Local `main` (3fd9ca3) adds 3 unpushed commits dated October 27.

## Author claims (not independently verified)

- The user states that the repository has been public since **2026-04-15**.
  This is **inconsistent** with GitHub's creation timestamp of 2026-04-18
  17:59 UTC: a repository cannot be public before it exists. 2026-04-15 matches
  the first local commit. An earlier public location (another host, an earlier
  repository name, or a deleted repository) would need its own evidence. Ask
  the user (see [author information](joss-author-information.md)).
- A public [Reddit announcement](https://www.reddit.com/r/ElectricalEngineering/comments/1u7yn43/i_built_a_spice_simulator_in_c20_from_scratch/)
  links the repository. Its exact timestamp was not retrievable on
  November 3 (the JSON endpoint refused anonymous access). The post's adoption
  and performance statements are not evidence.

## Assessment against the JOSS gate

**Six-month public duration: met by the strict evidence, as of November 3.**

| Interval | Lower-bound date | Six months completed |
|---|---|---|
| Strict, evidenced (first public star) | 2026-05-02 23:03 UTC | 2026-11-02 23:03 UTC |
| Repository creation, if it was public at creation (not proven) | 2026-04-18 | 2026-10-18 |
| User's claim (inconsistent with GitHub) | 2026-04-15 | 2026-10-15 |

Any submission date from now on is more than six months after the evidenced
lower bound.

**"Active development spanning that period": partly met; this is the main
risk.**

- Development continues across May to October.
- No commits in July.
- Roughly two-thirds of commits and about 87% of source insertions came
  before the first public evidence.
- JOSS names "development concentrated into a few days or weeks" and "a
  repository where all significant work was added in a concentrated window"
  as rejection signals.
- The final decision is editorial. Make no statement of eligibility.

**Releases, public issues and pull requests:**

- Releases: met (two tags, two PyPI versions).
- Issues and pull requests: absent.
- The single-author route accepts multiple other indicators instead. See the
  open-practice row in the checklist.
- Gaps: a stated support channel, governance expectations, and community
  evidence in the paper.

## Remaining actions

| Action | Owner |
|---|---|
| Clarify the 2026-04-15 claim, or accept 2026-04-18 (creation) or 2026-05-02 (strict evidence) as the public-history start. | User |
| Decide whether and how the paper explains the April concentration of source insertions (for example, translation of ngspice device code with `tools/ngspice_migrate`). | User / J1 |
| Archive the raw API captures used here in `docs/evidence/joss/`. They are at present only in the session scratchpad. | Coordinator |
| Push current work. `origin/main` is at `b394d70` (October 15); public activity resumes only when it is pushed. | User |

No research use, adoption, author review or publication eligibility is inferred
from this record.
