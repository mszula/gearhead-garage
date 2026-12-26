#!/bin/sh
# Announces a release on the project's Discord server: its title, the first changes, a screenshot and
# the links. The release job of build.yml runs it after the release is out.
#   tools/discord_release.sh v0.1.2              post it to $DISCORD_WEBHOOK_URL
#   tools/discord_release.sh --print v0.1.2      only print the message
# Without the address (in a fork) there is nothing to do. Whoever knows it can write to the channel, so
# it goes to curl on stdin, not on the command line. Needs jq, curl and the repository's tags.
set -eu
PRINT=""
if [ "${1:-}" = --print ]; then PRINT=1; shift; fi
TAG="${1:?usage: $0 [--print] <tag>}"
REPO="https://github.com/${GITHUB_REPOSITORY:-mszula/gearhead-garage}"
cd "$(dirname "$0")/.."

# The commits' subjects are the release notes; the one that sets the version tells a player nothing
prev="$(git describe --tags --abbrev=0 --match 'v*' "$TAG^" 2>/dev/null || true)"
changes="$(git log --no-merges --pretty=%s "${prev:+$prev..}$TAG" | grep -v '^Set the version to ' || true)"

# The tag's own message is the title when it is one ("Gearhead Garage 0.1.2, with the fixes for ...")
name="Gearhead Garage ${TAG#v}"
title="$(git tag -l --format='%(contents:subject)' "$TAG")"
case "$title" in "$name"*) ;; *) title="$name" ;; esac
[ ${#title} -le 120 ] || title="$name"

# The picture is read at the tag, so an old post keeps it when the web page changes
message="$(printf '%s\n' "$changes" | jq -Rn --arg title "$title" \
	--arg release "$REPO/releases/tag/$TAG" \
	--arg picture "https://raw.githubusercontent.com/${REPO#https://github.com/}/$TAG/site/assets/screens/carlot.webp" \
	--argjson color "$((0xffb62b))" --argjson most 6 '
	# Markdown signs in a subject are plain text, but `code` stays code
	def plain: split("`") | to_entries
		| map(if .key % 2 == 0 then .value | gsub("(?<c>[*_~|\\[\\]])"; "\\\(.c)") else .value end) | join("`");
	[inputs | select(. != "")] as $all
	| ($all[:$most] | map("- " + plain)) as $shown
	| (if ($all | length) > $most then ["- [and \(($all | length) - $most) more](\($release))"] else [] end) as $more
	| {
		allowed_mentions: {parse: []},
		embeds: [{
			title: $title,
			url: $release,
			description: ($shown + $more
				+ ["", "**[Download](\($release))** · [Play in the browser](https://gearhead.dx9.eu/)"] | join("\n")),
			color: $color,
			image: {url: $picture}
		}]
	}')"

if [ -n "$PRINT" ]; then printf '%s\n' "$message"; exit; fi
if [ -z "${DISCORD_WEBHOOK_URL:-}" ]; then echo "DISCORD_WEBHOOK_URL is not set: nothing posted"; exit; fi
printf 'url = "%s"\n' "$DISCORD_WEBHOOK_URL" |
	curl -sS --fail-with-body --retry 3 -K - -H 'Content-Type: application/json' --data-binary "$message"
echo "Posted $TAG to Discord"
