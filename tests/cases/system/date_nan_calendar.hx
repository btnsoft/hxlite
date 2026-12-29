class Main {
    static function main() {
        var d = Date.fromTime(Math.NaN);
        var epoch = Date.fromTime(0);
        trace(d.toString() == epoch.toString(), d.getUTCFullYear(), Math.isNaN(d.getTime()));
        trace(d.getTimezoneOffset() == epoch.getTimezoneOffset());
    }
}
