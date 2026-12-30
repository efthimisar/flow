#!/bin/bash
# «Ενημέρωση»: κατεβάζει και εγκαθιστά τις τελευταίες εκδόσεις του Flow και όλων των plugins. Χωρίς zip, χωρίς σύνδεση στο GitHub.
# Πρώτη φορά, στο Terminal:  curl -fsSL https://raw.githubusercontent.com/efthimisar/flow/updater/tools/update.sh | bash
#
# Ασφάλεια: δεν αλλάζει τίποτα χωρίς ερώτηση, ούτε το ίδιο αυτό το αρχείο. Το εικονίδιο τρέχει το αντίγραφο που είναι στο Mac,
# όχι ό,τι βρει στο GitHub. Πριν από κάθε αλλαγή κρατιέται η προηγούμενη έκδοση, για επιστροφή.
#
# Ζει στο repo flow, στο branch updater, ξεχωριστά από τον κώδικα του Flow.
# Νέο plugin: μία γραμμή στο each. Το build του πρέπει να δημοσιεύει το zip σε GitHub release.

#      όνομα           repo           zip του release           τι έχει μέσα το zip
each() {
  "$1" "Flow"          Flow           Flow-macOS.zip            "Flow.app"
  "$1" "Prisma Synth"  prisma-synth   Prisma-Synth-mac.zip      "Prisma Synth.vst3"
  "$1" "Sample Synth"  sample-synth   Sample-Synth-mac.zip      "Sample Synth.vst3"
  "$1" "Nektar"        nectar         Nektar-macOS-arm64.zip    "Nektar.vst3"
  "$1" "Wave Drum"     wave-drum      Wave-Drum-mac.zip         "Wave Drum.vst3"
  "$1" "Tape Recorder" tape-recorder  TapeRecorder-macOS.zip    "Tape Recorder.vst3"
  "$1" "MIDI Looper"   midi-looper    MidiLooper-macOS.zip      "MIDI Looper.vst3" "MIDI Looper Inst.vst3"
}

ME=https://raw.githubusercontent.com/efthimisar/flow/updater/tools/update.sh
VST="$HOME/Library/Audio/Plug-Ins/VST3"
STATE="$HOME/Library/Application Support/Prisma Audio/Update"

main() {
  local a
  NEW=""; SAME=""; NONE=""; FAILED=""; COUNT=0
  if [ "$(uname -m)" != arm64 ]; then echo "Χρειάζεται Mac με Apple Silicon."; return 1; fi
  TMP="$(mktemp -d)" || return 1
  trap 'rm -rf "$TMP"' EXIT
  mkdir -p "$TMP/todo" "$STATE/installed" "$STATE/previous" || return 1

  tool || return 1

  # πού είναι τώρα το Flow
  APP=""
  for a in /Applications/Flow.app "$HOME/Applications/Flow.app"; do [ -d "$a" ] && { APP="$a"; break; }; done
  [ -z "$APP" ] && APP="$(mdfind "kMDItemCFBundleIdentifier == 'com.prismaaudio.flow'" 2>/dev/null | grep -v '/\.Trash/' | head -1)"
  [ -z "$APP" ] && APP=/Applications/Flow.app

  echo "Ψάχνω για νέες εκδόσεις..."
  each check
  echo

  if [ "$COUNT" -gt 0 ]; then
    echo "Νέες εκδόσεις, με την ώρα που ανέβηκαν:"
    cat "$TMP/list"
    echo
    echo "Αν κάποια δεν την περίμενες, ΜΗΝ προχωρήσεις και ρώτησε πρώτα."
    ask "Πάτα 1 και Enter για εγκατάσταση, ή σκέτο Enter για ακύρωση: "
    if [ "$REPLY" != 1 ]; then echo "Ακυρώθηκε. Δεν άλλαξε τίποτα."; return 0; fi
    flow_closed || return 1
    each apply
  elif [ -z "$FAILED" ] && [ -n "$(ls -A "$STATE/previous")" ]; then
    echo "Όλα είναι στην τελευταία έκδοση."
    ask "Σκέτο Enter για έξοδο, ή 2 και Enter για επιστροφή σε προηγούμενη έκδοση: "
    if [ "$REPLY" = 2 ]; then restore; return; fi
  fi

  echo
  [ -n "$NEW" ]    && echo "Εγκαταστάθηκαν:      ${NEW#, }"
  [ -n "$SAME" ]   && echo "Χωρίς αλλαγή:        ${SAME#, }"
  [ -n "$NONE" ]   && echo "Χωρίς έκδοση ακόμα:  ${NONE#, }"
  [ -n "$FAILED" ] && { echo "Δεν πέτυχαν:         ${FAILED#, }"; echo "Στείλε μου τις παραπάνω γραμμές."; return 1; }
  [ -n "$NEW" ]    && echo "Αν είχες ανοιχτό άλλο πρόγραμμα με plugins (π.χ. Ableton), κλείσε το και άνοιξέ το ξανά."
  echo "Έτοιμο."
}

# ask ερώτηση: η απάντηση πάει στο REPLY. Διαβάζει από το Terminal ακόμη κι όταν το script έρχεται από curl.
ask() {
  printf '%s' "$1"
  if [ -n "$UPDATE_ANSWER" ]; then REPLY="$UPDATE_ANSWER"; echo "$REPLY"; return; fi   # για τις δοκιμές στο GitHub
  REPLY=""; read -r REPLY 2>/dev/null </dev/tty || { REPLY=""; echo; }
}

flow_closed() {
  pgrep -x Flow >/dev/null 2>&1 || return 0
  echo "Το Flow είναι ανοιχτό. Κλείσε το και ξανατρέξε την «Ενημέρωση»."; return 1
}

# tool: το αντίγραφο αυτού του αρχείου στο Mac και το εικονίδιο. Αν άλλαξε στο GitHub, ρωτάει πριν το αλλάξει.
tool() {
  local mine="$STATE/update.sh" icon="$HOME/Desktop/Ενημέρωση.command" run
  run="$(printf '#!/bin/bash\nbash "$HOME/Library/Application Support/Prisma Audio/Update/update.sh"\n')"
  if curl -fsSL -o "$TMP/update.sh" "$ME" && [ "$(tail -1 "$TMP/update.sh")" = main ]; then
    if [ ! -f "$mine" ]; then
      cp "$TMP/update.sh" "$mine" || return 1
    elif ! cmp -s "$TMP/update.sh" "$mine"; then
      echo "Άλλαξε το ίδιο το εργαλείο της «Ενημέρωσης» (π.χ. επειδή μπήκε καινούριο plugin)."
      echo "Αν δεν το περίμενες, ΜΗΝ προχωρήσεις και ρώτησε πρώτα."
      ask "Πάτα 1 και Enter για να το αλλάξω, ή σκέτο Enter για να μείνει όπως είναι: "
      echo
      if [ "$REPLY" = 1 ]; then
        cp "$TMP/update.sh" "$mine.new" && mv "$mine.new" "$mine" || return 1
        rm -rf "$TMP"; exec bash "$mine"
      fi
    fi
  elif [ ! -f "$mine" ]; then
    echo "Δεν απάντησε το GitHub. Δοκίμασε ξανά αργότερα."; return 1
  fi
  if [ "$(cat "$icon" 2>/dev/null)" != "$run" ] && mkdir -p "$HOME/Desktop"; then
    printf '%s\n' "$run" > "$icon" && chmod +x "$icon" && echo "Το εικονίδιο «Ενημέρωση» είναι στην επιφάνεια εργασίας."
  fi
  # φαίνεται μόνο όταν το αντίγραφο στο Mac διαβάζει από αυτή τη διεύθυνση
  grep -qxF "ME=$ME" "$mine" && echo "«Ενημέρωση» 2 (από το repo του Flow)" && echo
  return 0
}

# πού μπαίνει κάθε αρχείο
target() { if [ "$1" = Flow.app ]; then echo "$APP"; else echo "$VST/$1"; fi; }

# check όνομα repo zip αρχείο...: βρίσκει αν υπάρχει νέα έκδοση, χωρίς να κατεβάσει κάτι
check() {
  local name="$1" repo="$2" zip="$3" reply code url when; shift 3
  # το GitHub απαντά με ανακατεύθυνση στο ακριβές release: από εκεί φαίνεται η έκδοση
  reply="$(curl -sS -I -o /dev/null -w '%{http_code} %{redirect_url}' "https://github.com/efthimisar/$repo/releases/latest/download/$zip")"
  code="${reply%% *}"; url="${reply#* }"
  if [ "$code" = 404 ]; then NONE="$NONE, $name"; return; fi
  if [ "$code" != 302 ] || [ -z "$url" ]; then
    echo "$name: δεν απάντησε το GitHub ($code)."; FAILED="$FAILED, $name"; return
  fi
  if [ "$(cat "$STATE/installed/$repo" 2>/dev/null)" = "$(stamp "$url" "$@")" ]; then SAME="$SAME, $name"; return; fi
  # η ώρα που ανέβηκε το αρχείο, όπως τη γράφει ο server του GitHub
  when="$(curl -sIL "$url" | tr -d '\r' | sed -n 's/^[Ll]ast-[Mm]odified: //p' | tail -1)"
  when="$(LC_ALL=C date -j -f '%a, %d %b %Y %T %Z' "$when" '+%d/%m/%Y %H:%M' 2>/dev/null)"
  printf '  - %s  (%s)\n' "$name" "${when:-άγνωστη ώρα}" >> "$TMP/list"
  echo "$url" > "$TMP/todo/$repo"
  COUNT=$((COUNT + 1))
}

# apply όνομα repo zip αρχείο...
apply() {
  local name="$1" repo="$2" url; shift 3
  [ -f "$TMP/todo/$repo" ] || return 0
  url="$(cat "$TMP/todo/$repo")"
  if install "$name" "$repo" "$url" "$@"; then
    stamp "$url" "$@" > "$STATE/installed/$repo"
    NEW="$NEW, $name"
  else
    FAILED="$FAILED, $name"
  fi
}

# stamp διεύθυνση αρχείο...: έκδοση και αποτύπωμα του εγκατεστημένου. Αν το αλλάξεις με το χέρι ή το σβήσεις, ξαναπροτείνεται.
stamp() {
  local item
  echo "$1"; shift
  for item in "$@"; do cat "$(target "$item")/Contents/MacOS/"* 2>/dev/null | cksum; done
}

# install όνομα repo διεύθυνση αρχείο...
install() {
  local name="$1" repo="$2" url="$3" dir="$TMP/$2" item dest; shift 3
  echo "$name: κατεβαίνει..."
  mkdir -p "$dir/new" "$dir/previous" &&
  curl -fL --progress-bar -o "$dir/a.zip" "$url" &&
  ditto -x -k "$dir/a.zip" "$dir/new" || { echo "$name: δεν κατέβηκε σωστά. Το παλιό έμεινε όπως ήταν."; return 1; }
  # πρώτα ελέγχονται όλα και φυλάγεται η προηγούμενη έκδοση, μετά αλλάζει οτιδήποτε
  for item in "$@"; do
    codesign --verify --deep "$dir/new/$item" || { echo "$name: το «$item» είναι χαλασμένο. Το παλιό έμεινε όπως ήταν."; return 1; }
    dest="$(target "$item")"
    if [ -e "$dest" ]; then
      ditto -c -k --keepParent "$dest" "$dir/previous/$item.zip" || { echo "$name: δεν μπόρεσα να φυλάξω την προηγούμενη έκδοση. Δεν άλλαξε τίποτα."; return 1; }
    fi
  done
  if [ -n "$(ls -A "$dir/previous")" ]; then
    rm -rf "$STATE/previous/$repo" && mv "$dir/previous" "$STATE/previous/$repo" || return 1
  fi
  for item in "$@"; do
    dest="$(target "$item")"
    put "$dir/new/$item" "$dest" "$dir/old" || { echo "$name: η εγκατάσταση απέτυχε. Το «$item» έμεινε όπως ήταν."; return 1; }
    echo "$name: εγκαταστάθηκε  ($dest)"
    if [ "${item##*.}" = vst3 ] && [ -e "/Library/Audio/Plug-Ins/VST3/$item" ]; then
      echo "$name: ΠΡΟΣΟΧΗ, υπάρχει και δεύτερο αντίγραφο στο /Library/Audio/Plug-Ins/VST3. Σβήσε το, για να μη φορτώνει το παλιό."
    fi
  done
}

# put νέο προορισμός προσωρινό: αντικατάσταση. Αν αποτύχει, ξαναμπαίνει ό,τι υπήρχε.
put() {
  xattr -dr com.apple.quarantine "$1" 2>/dev/null
  mkdir -p "$(dirname "$2")" || return 1
  if [ -e "$2" ]; then mv "$2" "$3" || return 1; fi
  if ditto "$1" "$2"; then rm -rf "$3"; return 0; fi
  rm -rf "$2"; [ -e "$3" ] && mv "$3" "$2"
  return 1
}

# επιστροφή σε προηγούμενη έκδοση
restore() {
  RN=0; each offer
  ask "Ποιο να γυρίσει πίσω; Αριθμός και Enter, ή σκέτο Enter για ακύρωση: "
  PICK="$REPLY"; RN=0; DONE=0
  case "$PICK" in ''|*[!0-9]*) echo "Ακυρώθηκε. Δεν άλλαξε τίποτα."; return 0;; esac
  flow_closed || return 1
  each back
  [ "$DONE" = 1 ] || { echo "Δεν άλλαξε τίποτα."; return 1; }
}
offer() { [ -d "$STATE/previous/$2" ] || return 0; RN=$((RN + 1)); echo "  $RN = $1"; }
back() {
  local name="$1" repo="$2" item url; shift 3
  [ -d "$STATE/previous/$repo" ] || return 0
  RN=$((RN + 1)); [ "$RN" = "$PICK" ] || return 0
  for item in "$@"; do
    [ -f "$STATE/previous/$repo/$item.zip" ] || continue
    mkdir -p "$TMP/back" &&
    ditto -x -k "$STATE/previous/$repo/$item.zip" "$TMP/back" &&
    put "$TMP/back/$(basename "$(target "$item")")" "$(target "$item")" "$TMP/old" || { echo "$name: η επιστροφή απέτυχε."; return 1; }
  done
  # η έκδοση που απορρίφθηκε δεν ξαναπροτείνεται, μόνο η επόμενη
  url="$(head -1 "$STATE/installed/$repo")"
  stamp "$url" "$@" > "$STATE/installed/$repo"
  rm -rf "$STATE/previous/$repo"
  echo "$name: γύρισε στην προηγούμενη έκδοση. Η «Ενημέρωση» θα προτείνει ξανά όταν βγει νεότερη."
  DONE=1
}

main
