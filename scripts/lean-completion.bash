_lean_completions() {
    local cur prev words cword
    cur="${COMP_WORDS[COMP_CWORD]}"
    words=("${COMP_WORDS[@]}")
    cword=$COMP_CWORD

    local commands="topic node bag launch create -h --help"

    # Find workspace root by traversing up
    local current_dir="$PWD"
    local ws_root=""
    while [[ "$current_dir" != "/" ]]; do
        if [[ -f "$current_dir/.lean_workspace" ]]; then
            ws_root="$current_dir"
            break
        fi
        current_dir=$(dirname "$current_dir")
    done

    if [[ $cword -eq 1 ]]; then
        COMPREPLY=( $(compgen -W "$commands" -- "$cur") )
        return
    fi

    local command="${words[1]}"

    if [[ "$command" == "launch" ]]; then
        if [[ $cword -eq 2 ]]; then
            # Complete package names
            if [[ -n "$ws_root" && -d "$ws_root/src" ]]; then
                local pkgs=$(ls -1 "$ws_root/src/" 2>/dev/null)
                COMPREPLY=( $(compgen -W "$pkgs" -- "$cur") )
            fi
            return
        elif [[ $cword -eq 3 ]]; then
            # Complete launch file names
            local pkg="${words[2]}"
            if [[ -n "$ws_root" && -d "$ws_root/src/$pkg/launch" ]]; then
                local files=$(ls -1 "$ws_root/src/$pkg/launch/" 2>/dev/null | grep '\.py$')
                COMPREPLY=( $(compgen -W "$files" -- "$cur") )
            fi
            return
        fi
    elif [[ "$command" == "topic" ]]; then
        if [[ $cword -eq 2 ]]; then
            COMPREPLY=( $(compgen -W "list echo hz info pub -h --help" -- "$cur") )
            return
        elif [[ $cword -eq 3 && ("${words[2]}" == "echo" || "${words[2]}" == "hz" || "${words[2]}" == "info" || "${words[2]}" == "pub") ]]; then
            # Dynamically hit the CLI tool for live topics!
            if [[ -n "$(command -v lean)" ]]; then
                local topics=$(lean topic list 2>/dev/null | grep '^  /' | awk '{print $1}')
                COMPREPLY=( $(compgen -W "$topics" -- "$cur") )
            fi
            return
        fi
    elif [[ "$command" == "node" ]]; then
        if [[ $cword -eq 2 ]]; then
            COMPREPLY=( $(compgen -W "list info -h --help" -- "$cur") )
            return
        elif [[ $cword -eq 3 && "${words[2]}" == "info" ]]; then
            # Dynamically hit the CLI tool for live nodes!
            if [[ -n "$(command -v lean)" ]]; then
                local nodes=$(lean node list 2>/dev/null | grep '^  ' | awk '{print $1}')
                COMPREPLY=( $(compgen -W "$nodes" -- "$cur") )
            fi
            return
        fi
    elif [[ "$command" == "bag" ]]; then
        if [[ $cword -eq 2 ]]; then
            COMPREPLY=( $(compgen -W "record play info -h --help" -- "$cur") )
            return
        elif [[ $cword -eq 3 && ("${words[2]}" == "play" || "${words[2]}" == "info") ]]; then
            local files=$(ls -1 *.mcap 2>/dev/null)
            COMPREPLY=( $(compgen -W "$files" -- "$cur") )
            return
        elif [[ $cword -ge 4 && "${words[2]}" == "record" ]]; then
            if [[ "${words[3]}" == "-t" || "${words[3]}" == "--topics" ]]; then
                if [[ -n "$(command -v lean)" ]]; then
                    local topics=$(lean topic list 2>/dev/null | grep '^  /' | awk '{print $1}')
                    COMPREPLY=( $(compgen -W "$topics" -- "$cur") )
                fi
                return
            fi
            COMPREPLY=( $(compgen -W "--regex -t --topics" -- "$cur") )
            return
        fi
    elif [[ "$command" == "create" ]]; then
        if [[ $cword -eq 2 ]]; then
            COMPREPLY=( $(compgen -W "workspace pkg -h --help" -- "$cur") )
            return
        fi
    fi
}

complete -F _lean_completions lean
