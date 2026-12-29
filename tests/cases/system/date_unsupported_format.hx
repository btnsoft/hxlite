class Main {
    static function main() {
        for (s in ["%Q", "%R%J"]) {
            try trace(DateTools.format(Date.fromTime(0), s)) catch (e:Dynamic) trace(e);
        }
    }
}
