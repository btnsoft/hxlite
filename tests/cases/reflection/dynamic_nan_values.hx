class Main {
    static function main() {
        var nan:Dynamic = Math.isNaN;
        for (v in (["a", null, true, {}, 1, 1.5, Math.NaN, Math.POSITIVE_INFINITY]:Array<Dynamic>)) Sys.println(nan(v));
    }
}
