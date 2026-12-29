class Main {
    static function main() {
        var negative = Date.fromTime(-62182944000000.);
        var zero = Date.fromTime(-62149920000000.);
        Sys.println(negative.toString().substr(0, 6));
        Sys.println(zero.toString().substr(0, 5));
        Sys.println(negative.getUTCFullYear());
        Sys.println(zero.getUTCFullYear());
    }
}
