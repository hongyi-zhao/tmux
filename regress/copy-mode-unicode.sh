#!/bin/sh

PATH=/bin:/usr/bin
TERM=screen
export TERM

[ -z "$TEST_TMUX" ] && TEST_TMUX=$(readlink -f ../tmux)
TMP=$(mktemp -d) || exit 1
TMUX_TMPDIR="$TMP"
export TMUX_TMPDIR
TMUX=
case_number=0

stop_server()
{
	[ -z "$TMUX" ] || $TMUX kill-server >/dev/null 2>&1
}
cleanup()
{
	stop_server
	rm -rf "$TMP"
}
fail()
{
	echo "$*" >&2
	exit 1
}
trap cleanup 0 1 2 3 15

check_selection()
{
	name=$1
	mode=$2
	action=$3
	width=$4
	text=$5
	direction=$6
	expected=$7
	expected_hex=${8-}

	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x "$width" -y 5 -s unicode \
	    "printf '$text'; exec cat" || fail "$name: new-session"
	$TMUX set-option -g status off || fail "$name: status"
	$TMUX set-option -g window-size manual || fail "$name: size"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "$name: mode-keys"
	sleep 0.1

	$TMUX copy-mode -t unicode:0.0 || fail "$name: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "$name: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "$name: start-of-line"
	if [ "$direction" = backward ]; then
		$TMUX send-keys -t unicode:0.0 -X cursor-down || \
		    fail "$name: cursor-down"
		position=$($TMUX display-message -p -t unicode:0.0 \
		    '#{copy_cursor_x},#{copy_cursor_y}') || \
		    fail "$name: cursor position"
		[ "$position" = '0,1' ] ||
		    fail "$name: backward target is [$position], not [0,1]"
	fi

	$TMUX set-buffer sentinel || fail "$name: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X "$action" || \
	    fail "$name: $action"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "$name: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "$name: save-buffer"
	actual_hex=$(od -An -tx1 "$TMP/actual" | tr -d ' \n')
	if [ -n "$expected_hex" ]; then
		[ "$actual_hex" = "$expected_hex" ] ||
		    fail "$name ($mode): expected $expected_hex, got $actual_hex"
		return
	fi
	printf %s "$expected" >"$TMP/expected"
	if ! cmp -s "$TMP/expected" "$TMP/actual"; then
		expected_hex=$(od -An -tx1 "$TMP/expected" | tr -d ' \n')
		fail "$name ($mode, $action, $direction): expected $expected_hex, got $actual_hex"
	fi
}

# Boundary cases: paired angle brackets, Unicode indentation, and a bare
# prefix followed by an indented /path must all retain conservative bounds.
check_uri_boundary()
{
	name=$1
	mode=$2
	action=$3
	text=$4
	column=$5
	expected=$6
	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x 100 -y 8 -s unicode \
	    "printf '$text'; exec cat" || fail "uri-boundary-$name: new-session"
	$TMUX set-option -g status off || fail "uri-boundary-$name: status"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "uri-boundary-$name: mode-keys"
	sleep 0.1
	$TMUX copy-mode -t unicode:0.0 || fail "uri-boundary-$name: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "uri-boundary-$name: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "uri-boundary-$name: start-of-line"
	i=0
	while [ "$i" -lt "$column" ]; do
		$TMUX send-keys -t unicode:0.0 -X cursor-right || \
		    fail "uri-boundary-$name: cursor-right"
		i=$((i + 1))
	done
	$TMUX set-buffer sentinel || fail "uri-boundary-$name: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X "$action" || \
	    fail "uri-boundary-$name: $action"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "uri-boundary-$name: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "uri-boundary-$name: save-buffer"
	printf %s "$expected" >"$TMP/expected"
	cmp -s "$TMP/expected" "$TMP/actual" || \
	    fail "uri-boundary-$name ($mode, $action): copied result differs"
}

for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_boundary angle "$mode" "$action" \
		    'label <https://example.org/a>\n' 8 \
		    'https://example.org/a'
		check_uri_boundary nbsp "$mode" "$action" \
		    'label (https://example.org/\n  path/to/file)\n' 8 \
		    'https://example.org/path/to/file'
		check_uri_boundary ideographic-space "$mode" "$action" \
		    'label (https://example.org/\n　　path/to/file)\n' 8 \
		    'https://example.org/path/to/file'
		check_uri_boundary bare-prefix "$mode" "$action" \
		    'prefix\n  /path/to/file\n' 1 'prefix'
	done
done

for mode in emacs vi; do
	for action in select-word-unicode select-token-unicode; do
		# U+0020 is the last stored cell of the first wrapped row.
		check_selection trailing-space "$mode" "$action" 5 \
		    'abcd efgh' forward 'abcd'
		check_selection trailing-space "$mode" "$action" 5 \
		    'abcd efgh' backward 'efgh'

		# A word or token without a separator must still cross a soft wrap.
		check_selection no-separator "$mode" "$action" 4 \
		    'abcdefgh' forward 'abcdefgh'
		check_selection no-separator "$mode" "$action" 4 \
		    'abcdefgh' backward 'abcdefgh'

		# A wide character may wrap early without storing the unused column.
		check_selection wide-gap "$mode" "$action" 5 \
		    'abcd中efgh' forward 'abcd中efgh'
		check_selection wide-gap "$mode" "$action" 5 \
		    'abcd中efgh' backward 'abcd中efgh'
	done
done

# The opt-in actions must not change the native select-word buffer semantics.
for mode in emacs vi; do
	check_selection native-word "$mode" select-word 5 \
	    'abcd efgh' forward 'abcd' 616263640a
done

# URI/path candidates may be rendered as indented hard-line continuations.
# The copied result must contain the URI bytes only: no inserted newlines,
# indentation, or balanced prose delimiters.
check_uri_selection()
{
	mode=$1
	action=$2
	target=$3
	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x 120 -y 8 -s unicode \
	    "printf 'prefix (projects_2000_sample_document_exercises/\\n  references/\\n      papers/pdf_template_sources_20000101/Example2000/\\n  sample_index0000.00000v1.pdf)\\n'; exec cat" || \
	    fail "uri-hard-$mode: new-session"
	$TMUX set-option -g status off || fail "uri-hard-$mode: status"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "uri-hard-$mode: mode-keys"
	sleep 0.1
	$TMUX copy-mode -t unicode:0.0 || fail "uri-hard-$mode: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "uri-hard-$mode: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "uri-hard-$mode: start-of-line"
	if [ "$target" = continuation ]; then
		$TMUX send-keys -t unicode:0.0 -X cursor-down || \
		    fail "uri-hard-$mode-$action: cursor-down"
		column=3
		expected=projects_2000_sample_document_exercises/references/papers/pdf_template_sources_20000101/Example2000/sample_index0000.00000v1.pdf
	elif [ "$target" = prefix ]; then
		column=1
		expected=prefix
	else
		column=9
		expected=projects_2000_sample_document_exercises/references/papers/pdf_template_sources_20000101/Example2000/sample_index0000.00000v1.pdf
	fi
	i=0
	while [ "$i" -lt "$column" ]; do
		$TMUX send-keys -t unicode:0.0 -X cursor-right || \
		    fail "uri-hard-$mode: cursor-right"
		i=$((i + 1))
	done
	$TMUX set-buffer sentinel || fail "uri-hard-$mode: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X "$action" || \
	    fail "uri-hard-$mode-$action: $action"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "uri-hard-$mode-$action: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "uri-hard-$mode-$action: save-buffer"
	printf %s "$expected" >"$TMP/expected"
	cmp -s "$TMP/expected" "$TMP/actual" || \
	    fail "uri-hard-$mode-$action: copied URI differs"
}

for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_selection "$mode" "$action" first
		check_uri_selection "$mode" "$action" continuation
		check_uri_selection "$mode" "$action" prefix
	done
done

# Regression for citation wrappers: the path is embedded in path="..." and
# the indented final row carries a quoted metadata suffix.
check_uri_citation()
{
	mode=$1
	action=$2
	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x 180 -y 8 -s unicode \
	    "printf ':codex-file-citation{path=\"/home/tester/Desktop/example-sample-project/projects_2000_sample_document_exercises/references/templates/reference_assembly/\\n    reference_fig04_review.pdf\" purpose=\"output\"}\\n'; exec cat" || \
	    fail "uri-citation-$mode: new-session"
	$TMUX set-option -g status off || fail "uri-citation-$mode: status"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "uri-citation-$mode: mode-keys"
	sleep 0.1
	$TMUX copy-mode -t unicode:0.0 || fail "uri-citation-$mode: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "uri-citation-$mode: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "uri-citation-$mode: start-of-line"
	i=0
	while [ "$i" -lt 30 ]; do
		$TMUX send-keys -t unicode:0.0 -X cursor-right || \
		    fail "uri-citation-$mode: cursor-right"
		i=$((i + 1))
	done
	$TMUX set-buffer sentinel || fail "uri-citation-$mode: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X "$action" || \
	    fail "uri-citation-$mode: $action"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "uri-citation-$mode: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "uri-citation-$mode: save-buffer"
printf %s '/home/tester/Desktop/example-sample-project/projects_2000_sample_document_exercises/references/templates/reference_assembly/reference_fig04_review.pdf' >"$TMP/expected"
	cmp -s "$TMP/expected" "$TMP/actual" || \
	    fail "uri-citation-$mode-$action: copied URI differs"
}

for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_citation "$mode" "$action"
	done
done

# A URI or path broken over rows must be selected and copied whole: across a
# soft wrap, and across a forced break where the renderer (Claude Code, Codex)
# split an over-long word at the full row width.  There a middle fragment need
# not contain a separator and the final fragment may be followed by prose.
# Prose which merely continues after a URI at a row end must not be joined.
check_uri_wrap()
{
	name=$1
	mode=$2
	action=$3
	width=$4
	text=$5
	row=$6
	column=$7
	expected=$8
	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x "$width" -y 12 -s unicode \
	    "printf '$text'; exec cat" || fail "uri-wrap-$name: new-session"
	$TMUX set-option -g status off || fail "uri-wrap-$name: status"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "uri-wrap-$name: mode-keys"
	sleep 0.1
	$TMUX copy-mode -t unicode:0.0 || fail "uri-wrap-$name: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "uri-wrap-$name: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "uri-wrap-$name: start-of-line"
	i=0
	while [ "$i" -lt "$row" ]; do
		$TMUX send-keys -t unicode:0.0 -X cursor-down || \
		    fail "uri-wrap-$name: cursor-down"
		i=$((i + 1))
	done
	i=0
	while [ "$i" -lt "$column" ]; do
		$TMUX send-keys -t unicode:0.0 -X cursor-right || \
		    fail "uri-wrap-$name: cursor-right"
		i=$((i + 1))
	done
	position=$($TMUX display-message -p -t unicode:0.0 \
	    '#{copy_cursor_x},#{copy_cursor_y}') || \
	    fail "uri-wrap-$name: cursor position"
	[ "$position" = "$column,$row" ] ||
	    fail "uri-wrap-$name: target is [$position], not [$column,$row]"
	$TMUX set-buffer sentinel || fail "uri-wrap-$name: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X "$action" || \
	    fail "uri-wrap-$name: $action"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "uri-wrap-$name: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "uri-wrap-$name: save-buffer"
	printf %s "$expected" >"$TMP/expected"
	cmp -s "$TMP/expected" "$TMP/actual" || \
	    fail "uri-wrap-$name ($mode, $action): got [$(cat "$TMP/actual")]"
}

soft='x https://example.org/aaaa/bbbb/cccc/dddd/eeee y\n'
forced='* cd /home/user/Desktop/co\n    mputational_condensed_\n    matter/file.txt && ls\n'
forced_path=/home/user/Desktop/computational_condensed_matter/file.txt
short='  The guide is at https://example.org/x\n  and it covers the basics in more depth.\n'
full='  The full row ends at https://example.org/xyz\n  and more.\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap soft-first "$mode" "$action" 30 "$soft" 0 6 \
		    https://example.org/aaaa/bbbb/cccc/dddd/eeee
		check_uri_wrap soft-wrapped "$mode" "$action" 30 "$soft" 1 3 \
		    https://example.org/aaaa/bbbb/cccc/dddd/eeee
		check_uri_wrap forced-head "$mode" "$action" 40 "$forced" 0 8 \
		    "$forced_path"
		check_uri_wrap forced-middle "$mode" "$action" 40 "$forced" 1 6 \
		    "$forced_path"
		check_uri_wrap forced-tail "$mode" "$action" 40 "$forced" 2 6 \
		    "$forced_path"
		check_uri_wrap prose-short-row "$mode" "$action" 60 "$short" 0 20 \
		    https://example.org/x
		check_uri_wrap prose-full-row "$mode" "$action" 60 "$full" 0 26 \
		    https://example.org/xyz
	done
done

# Codex wraps at line-break opportunities: after '-' or '/' and between CJK
# characters, so a row can end short of the render width.  Its table rules and
# tool-output frames are one column wider than the wrapped text and must not
# raise the estimate.  The first case is a real Codex table cell (89 columns).
codex='   系统栏目          扫描页及核对结果\n  ━━━━━━━━━━━━━━━━  ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n   样例文件目录表    第 1 张单独成一页，文件第一行是用来测试的样例。演示版 PDF (/home/\n                     tester/Downloads/演示文件存放区/2000-示例甲-Lorem-ipsum-text-tests-\n                     on-an-index-γ-with-international-examples-Document-Edition-说明文\n                     件/示例文件上传电子版/样例文件目录表.pdf)\n  ────────────────  ─────────────────────────────────────────────────────────────────────\n   示例说明页        第 2、3 张合为两页，第 11 条与第 12 条衔接。首页示例标题栏、末页第\n'
codex_path=/home/tester/Downloads/演示文件存放区/2000-示例甲-Lorem-ipsum-text-tests-on-an-index-γ-with-international-examples-Document-Edition-说明文件/示例文件上传电子版/样例文件目录表.pdf
tail='━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n  这是一段用来确定渲染宽度的。\n\n  /srv/项目数据集/报告备案文\n  件/v2.pdf 已上传\n━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━\n'
slash='  这是一段用来确定渲染宽度的。\n\n  run it from /usr/local/share/\n  and then type make install.\n'
cjk='  这是一段用来确定渲染宽度的。\n\n  see /home/user/项目资料文件\n  继续说明内容，以及更多文字\n'
short='  这是一段用来确定渲染宽度的。\n\n  文件一二三四\n  五六/七.txt\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap codex-row2 "$mode" "$action" 89 "$codex" 3 30 "$codex_path"
		check_uri_wrap codex-row3 "$mode" "$action" 89 "$codex" 4 30 "$codex_path"
		check_uri_wrap codex-row4 "$mode" "$action" 89 "$codex" 5 21 "$codex_path"
		check_uri_wrap cjk-tail-upper "$mode" "$action" 31 "$tail" 3 6 \
		    /srv/项目数据集/报告备案文件/v2.pdf
		check_uri_wrap cjk-tail-lower "$mode" "$action" 31 "$tail" 4 2 \
		    /srv/项目数据集/报告备案文件/v2.pdf
		check_uri_wrap slash-prose "$mode" "$action" 31 "$slash" 2 16 \
		    /usr/local/share/
		check_uri_wrap cjk-prose "$mode" "$action" 31 "$cjk" 2 8 \
		    /home/user/项目资料文件
		check_uri_wrap natural-end "$mode" "$action" 31 "$short" 3 2 \
		    五六/七.txt
	done
done

# A full row that ends in a complete path, followed by ordinary text, must not
# be joined: the row widths match a split word, so the continuation decides.
# A path that starts after other text joins only a continuation that shows a
# path (separator, URI character, extension, digits with letters); a row that
# is one run joins only a continuation with the same indent; a bar of
# punctuation (a diffstat) is never part of a word.
en='  cp /usr/local/share/doc/tmux/examples\n  another copy is kept in the archive.\n'
zh='  这是一段用来确定渲染宽度的。\n\n  see /home/user/a项目资料文件\n  继续说明内容，以及更多文字\n'
bar='  a.txt | 13 +++++++++++++++++++++------\n      dir/next/file.md |  3 +-\n'
listing='  Wrote 3 lines to\n   src/some/path/Wrapper.java\n     1 package x;\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap full-row-prose "$mode" "$action" 40 "$en" 0 6 \
		    /usr/local/share/doc/tmux/examples
		check_uri_wrap full-row-cjk-prose "$mode" "$action" 31 "$zh" 2 8 \
		    /home/user/a项目资料文件
		check_uri_wrap diffstat-bar "$mode" "$action" 41 "$bar" 1 8 \
		    dir/next/file.md
		check_uri_wrap listing-indent "$mode" "$action" 30 "$listing" 1 6 \
		    src/some/path/Wrapper.java
	done
done

# A path that starts after other text and ends at a full row in a character
# that no complete token ends in ('#', '-', ...) is a split word even when its
# plain continuation is followed by more text.
anchor='  see https://example.org/docs/page.md#\n  section-name for details\n'
slug='  see https://example.org/docs/page.md#some-\n  section for details\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap open-anchor "$mode" "$action" 40 "$anchor" 0 10 \
		    https://example.org/docs/page.md#section-name
		check_uri_wrap open-slug "$mode" "$action" 45 "$slug" 1 4 \
		    https://example.org/docs/page.md#some-section
	done
done

# A wrapped diff line repeats its sign below a blank gutter (Claude Code).  The
# sign is not part of a token.  The cut fell inside the run when the line above
# is as wide as the widest line of the diff (one column narrower when the next
# character is wide), and on a space when it is narrower.
diff_exact='  10 +a\n  11 +cp /srv/data/project/very/long/fi\n     +le.txt /tmp\n  12 +b\n'
diff_space='  20 +cp /srv/data/project/very/long/names\n  21 +cp /srv/data/project/very/long/name \n     +other.txt /tmp\n'
diff_wide='  30 +cp /srv/data/project/very/long/names\n  31 +cp /srv/资料/项目ab/很长的目录/文件\n     +名.txt /tmp\n'
diff_padded='  10  short                                   \n  11 +cp /srv/data/project/very/long/fi\n     +le.txt /tmp\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap diff-exact-lower "$mode" "$action" 60 "$diff_exact" \
		    2 7 /srv/data/project/very/long/file.txt
		check_uri_wrap diff-exact-upper "$mode" "$action" 60 "$diff_exact" \
		    1 12 /srv/data/project/very/long/file.txt
		check_uri_wrap diff-soft-upper "$mode" "$action" 24 "$diff_exact" \
		    3 7 /srv/data/project/very/long/file.txt
		check_uri_wrap diff-space-upper "$mode" "$action" 60 "$diff_space" \
		    1 12 /srv/data/project/very/long/name
		check_uri_wrap diff-wide "$mode" "$action" 60 "$diff_wide" 2 6 \
		    /srv/资料/项目ab/很长的目录/文件名.txt
		check_uri_wrap diff-padded "$mode" "$action" 44 "$diff_padded" \
		    3 7 /srv/data/project/very/long/file.txt
	done
	check_uri_wrap diff-space-lower "$mode" select-token-unicode 60 \
	    "$diff_space" 2 7 other.txt
done

# Hyperlinks and styles tell what the row widths cannot.  Runs carrying
# different links, or each drawn in its own style (inline code, then prose),
# are different words; runs carrying one link whose URI continues across the
# boundary are one word; a split inline code span keeps its style.
code_split='  see \033[38;5;69mhttps://example.org/docs/page#sec\033[39m\n  \033[38;5;69mtion-name\033[39m for details\n'
code_end='  see \033[38;5;69mhttps://example.org/docs/pages.md\033[39m\n  v2.0.1 is new\n'
link_split='  To \033]8;id=x;https://github.com/someone/headless-im.git\033\\https://github.com/someone/h\033]8;;\033\\\n     \033]8;id=x;https://github.com/someone/headless-im.git\033\\eadless-im.git\033]8;;\033\\ and more\n  a much longer row of plain text that is wider\n'
grey_row='\033[38;5;241m  > {"wav": "/home/user/.config/app/data/very/long/nt_\033[39m\n     data/Ori/0123456789abcdef0123456789abcdef.amr\n'
link_end='  see \033]8;;https://a.example/very/long/path/x\033\\https://a.example/very/long/path/x\033]8;;\033\\\n  file_name.txt is next\n'
for mode in emacs vi; do
	for action in select-uri-unicode select-token-unicode; do
		check_uri_wrap code-split "$mode" "$action" 60 "$code_split" 1 4 \
		    https://example.org/docs/page#section-name
		check_uri_wrap code-end "$mode" "$action" 60 "$code_end" 0 10 \
		    https://example.org/docs/pages.md
		check_uri_wrap link-split "$mode" "$action" 60 "$link_split" 1 8 \
		    https://github.com/someone/headless-im.git
		check_uri_wrap link-end "$mode" "$action" 60 "$link_end" 0 10 \
		    https://a.example/very/long/path/x
		check_uri_wrap grey-row "$mode" "$action" 60 "$grey_row" 1 8 \
		    /home/user/.config/app/data/very/long/nt_data/Ori/0123456789abcdef0123456789abcdef.amr
	done
done

# A paragraph that a program (Codex, Claude Code) wrapped at its render width
# is copied as one line: the newline and the continuation's indent are left
# out and the space the wrap took is put back (none after a hyphen, nor
# between wide characters unless the next one would have fitted; a curly quote
# touching a wide character counts as wide), without the spaces a line was
# padded with past the pane width.  After a row which a word filled exactly,
# Claude Code's next row holds a column less.  A diff, a numbered listing (a
# file preview) and command output below ⎿ are cut inside words at their own
# width: for output below ⎿ the pane's less five columns (a diff's less seven)
# unless a line nearby is wider than the pane or a message nearby was drawn
# narrower, and a column more than its widest row when output nearby was cut
# that wide.  A row of output a column short of that goes on with a space
# unless the next starts with one; a part which took a wide character over the
# edge was wrapped at its last space or before that character; a tab expanded
# where the output was cut leaves a space, and a line with tabs that became too
# wide is wrapped at words.  Commands shown below ⎿ ("$ ls") do not count
# towards the width of the output.  Tool headers, errors and the text
# Claude Code writes itself below ⎿ are wrapped at words, cutting only words
# longer than a row, and the working directory notice is cut anywhere.  Codex
# moves a run of wide characters after a space to the next row as a whole, and
# continues a table cell under its text.  A word
# drawn after padding far past the pane width does not count towards the
# width, and a rule from the first column (a prompt box) ends the text above.
# List items, short rows, numbered lines of tool output (as from grep -n, also
# over several files, also when the first was cut onto several rows) unless
# the number goes down, alike lines, a here-document's first line, a
# truncation note and rectangles keep their rows.  A wide character which did
# not fit at the end of a soft-wrapped row leaves no gap.
# select-line-unicode extends select-line over the rows of such a paragraph.
check_prose()
{
	name=$1
	mode=$2
	width=$3
	text=$4
	row=$5
	column=$6
	end=$7
	expected=$8
	rect=${9-}
	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x "$width" -y 12 -s unicode \
	    "printf '$text'; exec cat" || fail "prose-$name: new-session"
	$TMUX set-option -g status off || fail "prose-$name: status"
	$TMUX set-window-option -g mode-keys "$mode" || \
	    fail "prose-$name: mode-keys"
	sleep 0.1
	$TMUX copy-mode -t unicode:0.0 || fail "prose-$name: copy-mode"
	$TMUX send-keys -t unicode:0.0 -X history-top || \
	    fail "prose-$name: history-top"
	$TMUX send-keys -t unicode:0.0 -X start-of-line || \
	    fail "prose-$name: start-of-line"
	if [ "$row" -gt 0 ]; then
		$TMUX send-keys -t unicode:0.0 -N "$row" -X cursor-down || \
		    fail "prose-$name: cursor-down"
	fi
	if [ "$column" -gt 0 ]; then
		$TMUX send-keys -t unicode:0.0 -N "$column" -X cursor-right || \
		    fail "prose-$name: cursor-right"
	fi
	if [ "$end" = line ] || [ "$end" = token-line ]; then
		# The third click follows the token selection of the second.
		if [ "$end" = token-line ]; then
			$TMUX send-keys -t unicode:0.0 -X select-token-unicode || \
			    fail "prose-$name: select-token-unicode"
		fi
		$TMUX send-keys -t unicode:0.0 -X select-line-unicode || \
		    fail "prose-$name: select-line-unicode"
	else
		if [ -n "$rect" ]; then
			$TMUX send-keys -t unicode:0.0 -X rectangle-on || \
			    fail "prose-$name: rectangle-on"
		fi
		$TMUX send-keys -t unicode:0.0 -X begin-selection || \
		    fail "prose-$name: begin-selection"
		$TMUX send-keys -t unicode:0.0 -N $((end - row)) \
		    -X cursor-down || fail "prose-$name: cursor-down"
		$TMUX send-keys -t unicode:0.0 -X end-of-line || \
		    fail "prose-$name: end-of-line"
	fi
	$TMUX set-buffer sentinel || fail "prose-$name: set-buffer"
	$TMUX send-keys -t unicode:0.0 -X copy-selection-no-clear || \
	    fail "prose-$name: copy-selection"
	$TMUX save-buffer "$TMP/actual" || fail "prose-$name: save-buffer"
	printf %s "$expected" >"$TMP/expected"
	if ! cmp -s "$TMP/expected" "$TMP/actual"; then
		fail "prose-$name ($mode): expected [$expected], got [$(cat "$TMP/actual")]"
	fi
}

cjk='• 测试用 UI 组件可以自动加载多行的文本，选取 01 月 02 日创建的四个文档的示例，将页面\n  上的标题、文字和图片按顺序对齐，再和示例中已有内容逐项核对。\n'
cjk_line='测试用 UI 组件可以自动加载多行的文本，选取 01 月 02 日创建的四个文档的示例，将页面上的标题、文字和图片按顺序对齐，再和示例中已有内容逐项核对。'
words='intro line\n• The quick brown fox jumps over the lazy dog and keeps running far\n  away from the farm before the sun goes down and the night falls\n  over the quiet valley.\n• Next item\n'
words_line='The quick brown fox jumps over the lazy dog and keeps running far away from the farm before the sun goes down and the night falls over the quiet valley.'
mixed='• 在用出口除了常规探测，还要接受经过很多检查，包括 Git、Linux HEAD、DuckDuckGo\n  检查和 PACK 采样。\n'
hyphen='• This paragraph talks about a carefully designed self-\n  contained example of hyphen handling.\n'
items='• First item of a list that is long enough to reach the end\n• Second item\n'
short='• Files changed:\n  src/main.rs\n  other paragraph text that is clearly much longer than the short rows\n'
tool='• Ran ls -l\n  └ -rw-rw-r-- 1 user user 2048 Dec  2 08:38 a-very-long-file-name-number-one.pdf\n    -rw-rw-r-- 1 user user 4096 Dec  2 08:39 b.pdf\n'
header='● Bash(cd /tmp/project && make -j8 && ./run --verbose --output\n      /tmp/out.txt)\n'
redirect='● Bash(cd /tmp/project && ./run --verbose --flag-number-one --output\n      > /tmp/out.txt)\n'
listing='      3721          with mock.patch.object(module, "attribute_name") as m:\n      3722              m.return_value = 1\n'
truncated='● Read the three files that are listed below with a description to fill\n  … +14 lines (ctrl+o to expand)\n'
diff='  10  short\n  11 -This removed line is wrapped by the di\n     -ff view at its width and continues her\n     -e.\n  12 +An added line that is cut right after\n     +a space in the middle of the text.\n  20  short\n  21  A context line that the diff view wrap\n      s at the width of the diff, continuing\n       below.\n  22 +x\n'
preview='● Write(/tmp/notes.md)\n  ⎿  Wrote 5 lines to /tmp/notes.md\n       1 # Notes\n       2\n       3 User report: drag-copy of Codex prose in pane 2 (x1) \n         keeps the text.\n       4 Codex/Claude hard-wrap paragraphs at the render width\n          W; continuation rows are indented\n       5 Drag copy goes through `tmux-helper filter` (text onl\n         y: joins rows ending in "/").\n'
tool_gap='● Bash(sed -n 1,9p check.py)\n  ⎿  import os\n\n     # comparisons, not an old cached speed or a single noisy sample of it\n     sticky = self.sticky_name\n'
tool_code='● Bash(sed -n 9,12p check.py)\n  ⎿          # A markedly slow route needs two consecutive same-round\n             # comparisons, not an old cached speed or a single noisy sample.\n             sticky = self.sticky_name\n'
after_tool='● Bash(ls)\n  ⎿  a.txt\n\n● The quick brown fox jumps over the lazy dog and keeps running far\n  away from the farm before the sun goes down.\n'
tool_cut='● Bash(curl -sI http://a.example)\n  ⎿  code=200 ip=198.51.100.1\n     21 t=2.526241 http=2\n     HTTP/2 200\n     … +26 lines (ctrl+o to\n     expand)\n'
tool_apart='● Bash(ls /tmp/tmux-1000/ /tmp/missing 2>&1 | head; echo exit=$?; date)\n  ⎿  default\n     ls: cannot access "/tmp/missing": No such file or directory\n     tmux_session_examples\n     … +8 lines (ctrl+o to expand)\n'
tool_notice='● Bash(cd /tmp && ls)\n  ⎿  Shell cwd was reset to\n     /home/user/Public/repo/github.com/tmux\n'
tool_carried='● Bash(grep -c x a.go)\n  ⎿  alpha beta gamma delta epsilon zeta eta\n      theta iota kappa\n     … +3 lines (ctrl+o to expand)\n'
tool_numbered='● Bash(grep -n x f)\n  ⎿  12:alpha beta gamma delta epsilon zeta eta\n     13:theta\n     … +3 lines (ctrl+o to expand)\n'
codex_tool='• Ran git log --oneline\n  └ commit message that is long enough to be wrapped by codex at the\n    pane width here\n'
carried='● Bash(cd /tmp/project && make\n      -j8 && ./run /var/lib/a\n      pplication/output.log)\n'
placed='● Bash(cd /tmp && grep -n\n      ^window_copy_unicode_diff_continue\n      prose2.c | head -3)\n'
heredoc='● Bash(cd /tmp/project && python3 -I - <<EOF\n      import sys; print(sys.argv)…)\n'
gap='abcdefghi中x\n'
prompt='❯ 换成定时器\n  但是这种方式对应这种一次性任务，增加了\n  系统负担，而且不符合systemd的用法惯例\n  ，这个主要是用于永久长时间情况的某种反\n  复任务啊。\n\n  Bash(command -v claude; readlink -f "$(command -v claude)"; claude --version | head -1)\n'
cjk_space='• 第一句话写在这里，然后有一个空格了。\n  第二句话接着写下去，很长很长很长很长很\n  长很长。\n'
kinsoku='• 这一行的末尾空出两列，因为后面跟着的是括号\n  （注：括号不能单独留在行尾）后面还有很多很多\n  字。\n'
tool_short='● Bash(ls)\n  ⎿  a.txt\n     b.txt\n     c.txt\n'
tool_cutword='● Bash(printf x)\n  ⎿  abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abc\n     de abcde\n'
notice_cut='● Bash(cd /tmp && ls)\n  ⎿  Shell cwd was reset to /home/user/Pu\n     blic/repo/github.com/tmux\n'
notice_rows='● Bash(cd /tmp && ls)\n  ⎿  Shell cwd was reset to\n     /home/user/Public/repo/gi\n     thub.com/tmux\n'
tool_tab='● Bash(printf x)\n  ⎿  a       b       c       d       e       f       g       h\n     i       j       k       l\n'
tool_tab_gap='● Bash(printf x)\n  ⎿  w1      w2      w3      w4      w5      w6      w7      w8      ab\n        Z\n'
tool_alike='● Bash(tmux list-panes -a -F x)\n  ⎿  %%0 child pid 4242 cwd /home/user/Public/repo/github.com/tmux cmd bash\n     %%5 child pid 4343\n'
preview_exact='● Bash(grep -a prose regress.log | cut -c1-140)\n  ⎿  prose-tool-notice (emacs): expected [Shell cwd was reset to /hom\n     e/user/Public/repo/github.com/tmux], got [Shell cwd was reset to\n     prose-heredoc (emacs): expected [Bash(cd /tmp/project && python3\n     … +5 lines (ctrl+o to expand)\n'
padded='● The quick brown fox jumps over the lazy dog and keeps running far%8s\n  away from the farm before the sun goes down.\n'
header_fit='● Bash(cd /tmp/project && ./configure &&\n      make -j16 && ./run --quiet -v\n      out)\n'
header_marker='● Bash(cd /tmp/project && ./configure -q\n      && make -j16 && ./run --quiet\n      out)\n'
stray='● The quick brown fox jumps over the lazy dog and keeps running far\n  away from the farm before the sun goes down.\n  short%99stok\n'
frame='● Bash(ls)\n  ⎿  Compacting at auto window · /autocompact\n\n──────────────────────────────────────────────────\n      prose2.c | sed -n 1,34p)\n  ⎿  Running…\n'
diff_wide='  20  short\n  21  The fix that the diff view cuts at its width was 2\n      026-12-04, with a parser change and a test of it 1\n      2 more fixes.\n  22 +x\n'
tool_text='● User answered the questions:\n  ⎿  · The confirmation page is now open, and reads Your Response: Agree to\n     Download Test Files, with a link that cannot be undone.\n'
tool_tabwrap='● Bash(grep -rn GRID_FLAG_TAB .)\n  ⎿  input.c:1358:                   grid_set_tab(&gc, width);\n     screen.c:886:                   } else if (gce->flags &\n     GRID_FLAG_TAB) {\n     … +12 lines (ctrl+o to expand)\n'
codex_cjk_word='• 我们想测试在 Android\n  模拟器里渲染多行示例文本，可以使用普通文本、带标点以及缩进的段落。\n'
codex_cell='• 方案对比\n\n   方案          viewer\n   已经做到什么  能在指定会话加载旧消息。对一条尚未自动下载的文件消息，它可\n                 以点击下载并返回本地路径。\n'
tool_command='  Listing 1 directory… (ctrl+o to expand)\n  ⎿  $ ls -d /tmp/th-* 2>/dev/null; ls /tmp/th-prose 2>/dev/null\n     | head; cat /tmp/th-fix/toolcut.py\n  ⎿  Running…\n  ⎿  /home/user/Documents/Documents.git/alpha-collection-doc\n     uments-for-validation-and-regressions/2026-2027-2\n     … +11 lines (ctrl+o to expand)\n'
tool_down='● Bash(python3 dump.py)\n  ⎿  16 | claude | /home/user/Desktop/doc-rendering-examples | 120x30 |\n      3 | main:0.3 | 91x22 | codex\n'
tool_wider='● Bash(printf x)\n  ⎿  abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abc\n     de abcde\n\n● Bash(cat notes.txt)\n  ⎿  - corpus files: f0 sample-config (ls -t | head -3), f5 demo-input-01\n     (head -2), f2 this session,\n'
cut_straddle='● Bash(cat notes.txt)\n  ⎿  Release notes for the parser and the indexer were:\n     解析器与索引器已重建\n     完成，结果见附录。\n'
cut_split='● Bash(ls -d /srv/archive/*)\n  ⎿  /srv/archive/2026/12/04/nightly-build-of-the-parser-and-indexer/table\n     字\n     段说明.txt\n'
preview_pane='● Bash(python3 check.py)\n  ⎿  stencil: 400 entries; hermiticity error 1.1e-16; real-space and Bloch\n     spectrum error 1.0e-14\n     … +2 lines (ctrl+o to expand)\n'
error_text='● Bash(python3 -m pip install foo)\n  ⎿  Error: Exit code 1\n     error: the requested package could not be installed since the active\n     environment is managed by the system package manager\n     … +3 lines (ctrl+o to expand)\n'
carried_text='● The quick brown fox jumps over the lazy dog and then keeps going far\n  from the farm before the sun goes down and the dark falls on\n  meadows of the quiet valley.\n'
curly_cjk='● 这一段说明写得很长，就是为了让这一行正好在一个左引号处折“\n  截断”的位置要按宽度判断。\n'
cut_numbered='● Bash(grep -n x notes.txt)\n  ⎿  12:alpha-beta-gamma-delta-epsilon-zeta-eta-theta-iota-kappa-lambda-mu-\n     xi-omicron-pi-rho-sigma-tau-upsilon-phi-chi-psi-omega-and-the-end-of-\n     13:theta\n'
diff_pane='● Update(notes.md)\n  ⎿  Added 1 line\n       10  short\n       11  The fix that the diff view cuts at its width is done, and the\n           test of it now passes.\n       12  end\n'
tool_indent='● Bash(cat notes.txt)\n  ⎿  stencil: 40 entries; hermiticity error 1.1e-16; checked against Bloch\n      indented next line\n'
cut_narrower='● The output below was drawn in a narrower pane, so this message\n  wrapped early.\n\n● Bash(ls -d /home/user/Documents/*/*)\n  ⎿  /home/user/Documents/Documents.git/alpha-collection-doc\n     uments-for-validation-and-regressions/2026-2027-2\n'
for mode in emacs vi; do
	# In vi mode a line selection (as with select-line) and a rectangle that
	# reaches past the end of a row keep the final newline.
	nl=
	[ "$mode" = vi ] && nl='
'
	check_prose cjk "$mode" 84 "$cjk" 0 2 1 "$cjk_line"
	check_prose words "$mode" 70 "$words" 1 2 3 "$words_line"
	check_prose mixed "$mode" 80 "$mixed" 0 2 1 \
	    '在用出口除了常规探测，还要接受经过很多检查，包括 Git、Linux HEAD、DuckDuckGo 检查和 PACK 采样。'
	check_prose hyphen "$mode" 56 "$hyphen" 0 2 1 \
	    'This paragraph talks about a carefully designed self-contained example of hyphen handling.'
	check_prose header "$mode" 64 "$header" 0 0 1 \
	    '● Bash(cd /tmp/project && make -j8 && ./run --verbose --output /tmp/out.txt)'
	check_prose redirect "$mode" 69 "$redirect" 0 0 1 \
	    '● Bash(cd /tmp/project && ./run --verbose --flag-number-one --output > /tmp/out.txt)'
	check_prose diff-exact "$mode" 60 "$diff" 1 0 3 \
	    '  11 -This removed line is wrapped by the diff view at its width and continues here.'
	check_prose diff-space "$mode" 60 "$diff" 4 0 5 \
	    '  12 +An added line that is cut right after a space in the middle of the text.'
	check_prose diff-context "$mode" 60 "$diff" 7 0 9 \
	    '  21  A context line that the diff view wraps at the width of the diff, continuing below.'
	check_prose items "$mode" 60 "$items" 0 2 1 'First item of a list that is long enough to reach the end
• Second item'
	check_prose short "$mode" 80 "$short" 0 2 1 'Files changed:
  src/main.rs'
	check_prose tool "$mode" 86 "$tool" 1 4 2 '-rw-rw-r-- 1 user user 2048 Dec  2 08:38 a-very-long-file-name-number-one.pdf
    -rw-rw-r-- 1 user user 4096 Dec  2 08:39 b.pdf'
	check_prose listing "$mode" 79 "$listing" 0 6 1 '3721          with mock.patch.object(module, "attribute_name") as m:
      3722              m.return_value = 1'
	check_prose truncated "$mode" 74 "$truncated" 0 2 1 'Read the three files that are listed below with a description to fill
  … +14 lines (ctrl+o to expand)'
	check_prose rectangle "$mode" 84 "$cjk" 0 2 1 "测试用 UI 组件可以自动加载多行的文本，选取 01 月 02 日创建的四个文档的示例，将页面
上的标题、文字和图片按顺序对齐，再和示例中已有内容逐项核对。$nl" rect
	check_prose line-first "$mode" 70 "$words" 1 3 line "• $words_line$nl"
	check_prose line-middle "$mode" 70 "$words" 2 3 line "• $words_line$nl"
	check_prose line-last "$mode" 70 "$words" 3 3 line "• $words_line$nl"
	check_prose line-cjk "$mode" 84 "$cjk" 1 3 line "• $cjk_line$nl"
	check_prose line-item "$mode" 70 "$words" 4 3 line "• Next item$nl"
	check_prose line-before "$mode" 70 "$words" 0 3 line "intro line$nl"
	check_prose line-after-token "$mode" 70 "$words" 3 3 token-line \
	    "• $words_line$nl"
	check_prose line-cjk-after-token "$mode" 84 "$cjk" 1 10 token-line \
	    "• $cjk_line$nl"
	check_prose preview-space "$mode" 70 "$preview" 4 0 5 \
	    '       3 User report: drag-copy of Codex prose in pane 2 (x1) keeps the text.'
	check_prose preview-carried "$mode" 70 "$preview" 6 0 7 \
	    '       4 Codex/Claude hard-wrap paragraphs at the render width W; continuation rows are indented'
	check_prose preview-cut "$mode" 70 "$preview" 8 0 9 \
	    '       5 Drag copy goes through `tmux-helper filter` (text only: joins rows ending in "/").'
	check_prose tool-gap "$mode" 81 "$tool_gap" 3 5 4 '# comparisons, not an old cached speed or a single noisy sample of it
     sticky = self.sticky_name'
	check_prose tool-code "$mode" 80 "$tool_code" 2 13 3 '# comparisons, not an old cached speed or a single noisy sample.
             sticky = self.sticky_name'
	check_prose after-tool "$mode" 70 "$after_tool" 3 2 4 \
	    'The quick brown fox jumps over the lazy dog and keeps running far away from the farm before the sun goes down.'
	check_prose tool-cut "$mode" 34 "$tool_cut" 1 5 2 \
	    'code=200 ip=198.51.100.121 t=2.526241 http=2'
	check_prose tool-apart "$mode" 80 "$tool_apart" 2 5 3 'ls: cannot access "/tmp/missing": No such file or directory
     tmux_session_examples'
	check_prose tool-notice "$mode" 50 "$tool_notice" 1 5 2 \
	    'Shell cwd was reset to /home/user/Public/repo/github.com/tmux'
	check_prose tool-carried "$mode" 49 "$tool_carried" 1 5 2 \
	    'alpha beta gamma delta epsilon zeta eta theta iota kappa'
	check_prose tool-numbered "$mode" 52 "$tool_numbered" 1 5 2 '12:alpha beta gamma delta epsilon zeta eta
     13:theta'
	check_prose codex-tool "$mode" 70 "$codex_tool" 1 4 2 \
	    'commit message that is long enough to be wrapped by codex at the pane width here'
	check_prose header-carried "$mode" 30 "$carried" 0 0 2 \
	    '● Bash(cd /tmp/project && make -j8 && ./run /var/lib/application/output.log)'
	check_prose header-placed "$mode" 40 "$placed" 0 0 2 \
	    '● Bash(cd /tmp && grep -n ^window_copy_unicode_diff_continue prose2.c | head -3)'
	check_prose heredoc "$mode" 44 "$heredoc" 0 0 1 '● Bash(cd /tmp/project && python3 -I - <<EOF
      import sys; print(sys.argv)…)'
	check_prose wide-gap "$mode" 10 "$gap" 0 0 1 'abcdefghi中x'
	check_prose prompt "$mode" 40 "$prompt" 1 2 4 \
	    '但是这种方式对应这种一次性任务，增加了系统负担，而且不符合systemd的用法惯例，这个主要是用于永久长时间情况的某种反复任务啊。'
	check_prose cjk-space "$mode" 40 "$cjk_space" 0 2 2 \
	    '第一句话写在这里，然后有一个空格了。 第二句话接着写下去，很长很长很长很长很长很长。'
	check_prose kinsoku "$mode" 46 "$kinsoku" 0 2 2 \
	    '这一行的末尾空出两列，因为后面跟着的是括号（注：括号不能单独留在行尾）后面还有很多很多字。'
	check_prose tool-short "$mode" 74 "$tool_short" 1 5 3 'a.txt
     b.txt
     c.txt'
	check_prose tool-cutword "$mode" 79 "$tool_cutword" 1 5 2 \
	    'abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde abcde'
	check_prose notice-cut "$mode" 74 "$notice_cut" 1 5 2 \
	    'Shell cwd was reset to /home/user/Public/repo/github.com/tmux'
	check_prose notice-rows "$mode" 74 "$notice_rows" 1 5 3 \
	    'Shell cwd was reset to /home/user/Public/repo/github.com/tmux'
	check_prose tool-tab "$mode" 74 "$tool_tab" 1 5 2 \
	    'a       b       c       d       e       f       g       h i       j       k       l'
	check_prose tool-tab-gap "$mode" 79 "$tool_tab_gap" 1 5 2 \
	    'w1      w2      w3      w4      w5      w6      w7      w8      ab Z'
	check_prose tool-alike "$mode" 79 "$tool_alike" 1 5 2 '%0 child pid 4242 cwd /home/user/Public/repo/github.com/tmux cmd bash
     %5 child pid 4343'
	check_prose preview-exact "$mode" 74 "$preview_exact" 1 5 3 'prose-tool-notice (emacs): expected [Shell cwd was reset to /home/user/Public/repo/github.com/tmux], got [Shell cwd was reset to
     prose-heredoc (emacs): expected [Bash(cd /tmp/project && python3'
	check_prose padded "$mode" 70 "$padded" 0 2 2 \
	    'The quick brown fox jumps over the lazy dog and keeps running far away from the farm before the sun goes down.'
	check_prose header-fit "$mode" 40 "$header_fit" 0 0 2 \
	    '● Bash(cd /tmp/project && ./configure && make -j16 && ./run --quiet -v out)'
	check_prose header-marker "$mode" 40 "$header_marker" 0 0 2 \
	    '● Bash(cd /tmp/project && ./configure -q && make -j16 && ./run --quiet out)'
	check_prose stray "$mode" 70 "$stray" 0 2 1 \
	    'The quick brown fox jumps over the lazy dog and keeps running far away from the farm before the sun goes down.'
	check_prose frame "$mode" 50 "$frame" 3 0 4 '──────────────────────────────────────────────────
      prose2.c | sed -n 1,34p)'
	check_prose diff-wide "$mode" 40 "$diff_wide" 1 0 5 \
	    '  21  The fix that the diff view cuts at its width was 2026-12-04, with a parser change and a test of it 12 more fixes.'
	check_prose tool-text "$mode" 80 "$tool_text" 1 5 2 \
	    '· The confirmation page is now open, and reads Your Response: Agree to Download Test Files, with a link that cannot be undone.'
	check_prose tool-tabwrap "$mode" 79 "$tool_tabwrap" 1 5 3 'input.c:1358:                   grid_set_tab(&gc, width);
     screen.c:886:                   } else if (gce->flags & GRID_FLAG_TAB) {'
	check_prose codex-cjk-word "$mode" 80 "$codex_cjk_word" 0 2 1 \
	    '我们想测试在 Android 模拟器里渲染多行示例文本，可以使用普通文本、带标点以及缩进的段落。'
	check_prose codex-cell "$mode" 80 "$codex_cell" 3 3 4 \
	    '已经做到什么  能在指定会话加载旧消息。对一条尚未自动下载的文件消息，它可以点击下载并返回本地路径。'
	check_prose tool-command "$mode" 65 "$tool_command" 4 5 5 \
	    '/home/user/Documents/Documents.git/alpha-collection-documents-for-validation-and-regressions/2026-2027-2'
	check_prose tool-down "$mode" 76 "$tool_down" 1 5 2 \
	    '16 | claude | /home/user/Desktop/doc-rendering-examples | 120x30 | 3 | main:0.3 | 91x22 | codex'
	check_prose tool-wider "$mode" 80 "$tool_wider" 5 5 6 \
	    '- corpus files: f0 sample-config (ls -t | head -3), f5 demo-input-01 (head -2), f2 this session,'
	check_prose cut-straddle "$mode" 80 "$cut_straddle" 1 5 3 \
	    'Release notes for the parser and the indexer were: 解析器与索引器已重建完成，结果见附录。'
	check_prose cut-split "$mode" 80 "$cut_split" 1 5 3 \
	    '/srv/archive/2026/12/04/nightly-build-of-the-parser-and-indexer/table字段说明.txt'
	check_prose preview-pane "$mode" 80 "$preview_pane" 1 5 2 \
	    'stencil: 400 entries; hermiticity error 1.1e-16; real-space and Bloch spectrum error 1.0e-14'
	check_prose error-text "$mode" 80 "$error_text" 2 5 3 \
	    'error: the requested package could not be installed since the active environment is managed by the system package manager'
	check_prose carried-text "$mode" 70 "$carried_text" 0 2 2 \
	    'The quick brown fox jumps over the lazy dog and then keeps going far from the farm before the sun goes down and the dark falls on meadows of the quiet valley.'
	check_prose curly-cjk "$mode" 60 "$curly_cjk" 0 2 1 \
	    '这一段说明写得很长，就是为了让这一行正好在一个左引号处折“截断”的位置要按宽度判断。'
	check_prose cut-numbered "$mode" 80 "$cut_numbered" 1 5 3 '12:alpha-beta-gamma-delta-epsilon-zeta-eta-theta-iota-kappa-lambda-mu-xi-omicron-pi-rho-sigma-tau-upsilon-phi-chi-psi-omega-and-the-end-of-
     13:theta'
	check_prose diff-pane "$mode" 80 "$diff_pane" 3 11 4 \
	    'The fix that the diff view cuts at its width is done, and the test of it now passes.'
	check_prose tool-indent "$mode" 80 "$tool_indent" 1 5 2 'stencil: 40 entries; hermiticity error 1.1e-16; checked against Bloch
      indented next line'
	check_prose cut-narrower "$mode" 80 "$cut_narrower" 4 5 5 \
	    '/home/user/Documents/Documents.git/alpha-collection-documents-for-validation-and-regressions/2026-2027-2'
done

# pane_program_key_mode is the extended key mode the program asked for (the
# pane's own screen), also while the pane is in copy mode, where pane_key_mode
# shows the mode's screen.  The window is made after extended-keys is set, as
# "always" forces mode 1 when a screen is set up.
check_key_mode()
{
	name=$1
	keys=$2
	request=$3
	expected=$4

	stop_server
	case_number=$((case_number + 1))
	TMUX="$TEST_TMUX -Lunicode$$-$case_number -f/dev/null"
	$TMUX new-session -d -x 40 -y 5 -s keys || fail "$name: new-session"
	$TMUX set-option -s extended-keys "$keys" || fail "$name: extended-keys"
	$TMUX new-window -d -t keys:1 "printf '${request}ready'; exec cat" || \
	    fail "$name: new-window"
	n=0
	until $TMUX capture-pane -p -t keys:1 | grep -q ready; do
		n=$((n + 1))
		[ "$n" -lt 50 ] || fail "$name: the program did not start"
		sleep 0.1
	done
	out=$($TMUX display-message -p -t keys:1 \
	    '#{pane_in_mode} #{pane_key_mode}/#{pane_program_key_mode}')
	[ "$out" = "0 $expected/$expected" ] || \
	    fail "$name: out of copy mode: '$out', expected '0 $expected/$expected'"
	$TMUX copy-mode -t keys:1 || fail "$name: copy-mode"
	out=$($TMUX display-message -p -t keys:1 \
	    '#{pane_in_mode} #{pane_program_key_mode}')
	[ "$out" = "1 $expected" ] || \
	    fail "$name: in copy mode: '$out', expected '1 $expected'"
}
check_key_mode key-ext2 on '\033[>4;2m' 'Ext 2'
check_key_mode key-ext1 on '\033[>4;1m' 'Ext 1'
check_key_mode key-reset on '\033[>4;2m\033[>4n' VT10x
check_key_mode key-off off '\033[>4;2m' VT10x
check_key_mode key-always always '' 'Ext 1'

exit 0
