package tools;

private enum abstract Kind(Int) {
    var Space;
    var Identifier;
    var Literal;
    var Operator;
    var Directive;
}
private typedef Token = {kind:Kind, s:String}

private class Piece {
    public final tokens:Array<Token>;
    public final code:Array<Token>;
    public final names:Map<String,String> = [];
    public final directive:Bool;
    public final first:String;
    static final keywords = ("auto break case char const continue default do double else enum extern float for goto if inline int long "
        + "register restrict return short signed sizeof static struct switch typedef union unsigned void volatile while _Bool bool _Noreturn").split(" ");

    public function new(tokens:Array<Token>, makers:Array<String>) {
        this.tokens = tokens;
        directive = tokens.length==1 && tokens[0].kind==Directive;
        code = [for (t in tokens) if (t.kind!=Space && t.kind!=Directive) t];
        first = code.length>0 ? code[0].s : "";
        if (code.length>0) declarations(makers);
    }

    function declTag(i:Int, paren:Bool) {
        var j = i+1;
        if (j<code.length && code[j].kind==Identifier) {
            if (!paren && j+1<code.length && "{;".contains(code[j+1].s)) names[code[j].s] = "type";
            j++;
        }
        if (code[i].s!="enum" || j>=code.length || code[j].s!="{") return;
        var depth = 0;
        for (q in j...code.length) {
            var t = code[q];
            if ("({[".contains(t.s)) depth++;
            else if (")}]".contains(t.s)) {
                if (--depth==0) break;
            } else if (depth==1 && t.kind==Identifier && "{,".contains(code[q-1].s)) names[t.s] = "const";
        }
    }

    // Read file-scope declarators, skipping argument lists, arrays and structure bodies.
    function declarations(makers:Array<String>) {
        if (makers.contains(first) && code.length>2 && code[1].s=="(") {
            names[code[2].s] = Lambda.exists(code, t -> t.s=="{") ? "func" : "proto";
            return;
        }
        var flat:Array<Int> = [];
        var depth = 0, paren = false;
        for (i in 0...code.length) {
            var t = code[i];
            if (t.s=="(") paren = true;
            if (t.s=="struct" || t.s=="union" || t.s=="enum") declTag(i,paren);
            if (t.kind==Operator && "({[".contains(t.s)) {
                if (depth++ == 0) flat.push(i);
            } else if (t.kind==Operator && ")}]".contains(t.s)) depth--;
            else if (depth==0) flat.push(i);
        }
        var alias = first=="typedef";
        for (a in 1...flat.length) {
            var i = flat[a], s = code[i].s, prior = code[flat[a-1]];
            if (s=="(" && prior.s=="VEC") continue;
            var named = prior.kind==Identifier && !keywords.contains(prior.s);
            if (s=="(") {
                if (code[i+1].s=="*") names[code[i+2].s] = alias ? "type" : "var";
                else if (named) names[prior.s] = alias ? "type" : code[code.length-1].s=="}" ? "func" : "proto";
                return;
            }
            if ("=[;,".contains(s) && named) {
                if ((a>=2 || alias) && !(a==2 && ["struct","union","enum"].contains(first)))
                    names[prior.s] = alias ? "type" : "var";
                if (s!=",") return;
            }
            if (s=="=") return;
        }
    }

    public function internal(exports:Map<String,Bool>, makers:Array<String>):Bool {
        if (first=="typedef" || first=="__declspec" || makers.contains(first)) return false;
        for (i in 0...3) if (i<code.length && code[i].s=="static") return false;
        var fn = false;
        for (name => kind in names) {
            if (exports.exists(name)) return false;
            if (kind=="func" || kind=="proto") fn = true;
        }
        return fn;
    }
}

class CSource {
    public final macros:Array<String> = [];
    public final makers:Array<String> = [];
    final pieces:Array<Piece> = [];
    final text:String;

    public function new(text:String, source = false) {
        this.text = text;
        if (source) {
            for (name in matches(text,~/^\s*#define (\w+)/gm)) if (!macros.contains(name)) macros.push(name);
            for (name in matches(text,~/^\s*#define (\w+)\([\w, ]+\)\s/gm)) makers.push(name);
        }
        split();
    }
    public static function matches(s:String,pattern:EReg):Array<String> {
        var result = [];
        pattern.map(s, m -> {result.push(m.matched(1)); return "";});
        return result;
    }

    static function tokenize(s:String,emit:Token->Void) {
        var pattern = ~/(\s+|\/\*.*?\*\/|\/\/[^\n]*)|("(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*')|([A-Za-z_]\w*)|(\.?\d(?:[eEpP][+-]|[\w.])*)|(->|\.\.\.|.)/gs;
        pattern.map(s,function(m) {
            var kind:Kind = m.matched(1)!=null ? Space : m.matched(3)!=null ? Identifier : m.matched(5)!=null ? Operator : Literal;
            emit({kind:kind,s:m.matched(0)});
            return "";
        });
    }
    function split() {
        var cur:Array<Token> = [];
        var depth = 0, func = false, last = "";
        function flush() {
            if (cur.length>0) pieces.push(new Piece(cur,makers));
            cur = [];
            last = "";
            func = false;
        }
        function emit(t:Token) {
            if (t.kind==Directive && depth==0 && last=="") {
                flush();
                pieces.push(new Piece([t],makers));
                return;
            }
            cur.push(t);
            if (t.kind==Space) return;
            if (t.kind==Operator) {
                if ("({[".contains(t.s)) {
                    if (depth==0 && t.s=="{") func = last==")";
                    depth++;
                } else if (")}]".contains(t.s)) depth--;
            }
            last = t.s;
            if (depth==0 && (t.s==";" || (t.s=="}" && func))) flush();
        }
        var rows = text.split("\n"), i = 0;
        while (i<rows.length) {
            var start = i;
            if (rows[i].ltrim().startsWith("#")) {
                while (i<rows.length && rows[i].endsWith("\\")) i++;
                require(i<rows.length,"Unterminated preprocessor directive");
                emit({kind:Directive,s:rows.slice(start,++i).join("\n")+"\n"});
            } else {
                while (i<rows.length && !rows[i].ltrim().startsWith("#")) i++;
                tokenize(rows.slice(start,i).join("\n")+"\n",emit);
            }
        }
        require(depth==0,"Unbalanced C brackets");
        flush();
    }

    public function declarations(visit:(String,String)->Void) {
        for (p in pieces) for (name => kind in p.names) visit(name,kind);
    }
    public function owned(shared:Map<String,String>, exports:Map<String,Bool>, add:String->Void) {
        for (p in pieces) {
            var first = p.first;
            if (makers.contains(first) && new EReg("^#define "+first+"\\(name\\) bool","m").match(text)) first = "";
            for (name => kind in p.names) {
                if (kind=="proto" && first!="static") continue;
                if (first=="static" || kind=="type" || kind=="const" || makers.contains(first)
                    || (!shared.exists(name) && !exports.exists(name))) add(name);
            }
        }
        for (m in macros) add(m);
    }

    // Rename identifiers while preserving structure members, field access and designated initializers.
    static function rename(out:StringBuf, tokens:Array<Token>, code:Array<Token>, names:Map<String,String>, hide:Bool) {
        var last = "", prior = "", i = 0;
        var structs:Array<Bool> = [];
        for (t in tokens) {
            var s = t.s;
            if (t.kind==Directive) {
                var nested:Array<Token> = [];
                tokenize(s,nested.push);
                rename(out,nested,nested.filter(v -> v.kind!=Space),names,false);
                continue;
            }
            if (t.kind==Space) {out.add(s); continue;}
            if (hide) {out.add("static "); hide=false;}
            var next = ++i < code.length ? code[i].s : "";
            if (s=="{") structs.push(last=="struct" || last=="union" || prior=="struct" || prior=="union");
            else if (s=="}") structs.pop();
            var field = last=="." || last=="->" || (structs.length>0 && structs[structs.length-1] && next!="" && ";,:[".contains(next));
            out.add(t.kind==Identifier && !field && names.exists(s) ? names[s] : s);
            prior = last;
            last = s;
        }
    }

    public function write(out:StringBuf,names:Map<String,String>,exports:Map<String,Bool>,header:Bool,embed:Void->String) {
        for (p in pieces) {
            if (p.directive) {
                var s = p.tokens[0].s;
                if (!header && s.contains('"std_files.inc"')) out.add(embed());
                else if (!s.startsWith("#include")) {
                    if (header) out.add(s);
                    else rename(out,p.tokens,p.code,names,false);
                }
            } else rename(out,p.tokens,p.code,names,p.internal(exports,makers));
        }
        for (m in macros) out.add("#undef "+m+"\n");
    }
}
