# The release job checks out the tag without fetching the submodule.
set -eu
git archive --format=zip -o licenses.zip HEAD licenses/
url=$(git config -f .gitmodules submodule.biscotti.url)
commit=$(git rev-parse --verify HEAD:biscotti)
cat >SOURCE.txt <<END
App: $GITHUB_SERVER_URL/$GITHUB_REPOSITORY at tag $GITHUB_REF_NAME
Biscotti: $url at commit $commit
Biscotti's fetch scripts pin each library's source. See PINS in that commit.
END
