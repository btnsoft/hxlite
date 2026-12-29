class Main {
    static function main() {
        var r = ~/(a)/g;
        var program = r.replace("a", "$0");
        trace(program.length > 2, r.replace("a", "$00") == program);
        trace(r.replace("aba", "$0$1") == program + "ab" + program + "a");
        trace(r.replace("a", "$$0$&$01$+"));
    }
}
