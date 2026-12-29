class Main {
    static function main() {
        for (n in [-1500.5, -1000., -999., -2000.]) {
            var d = Date.fromTime(n);
            Sys.println(d.getUTCSeconds());
            try {
                d.getTimezoneOffset();
                Sys.println("ok");
            } catch (e:haxe.Exception) Sys.println(e.message);
        }
    }
}
