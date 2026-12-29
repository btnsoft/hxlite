class Main {
    static function main() {
        var a:Array<Int> = [2, 3];
        a.push(8);
        a[0] = 1;
        Sys.println(a[0] + a[2] + a.length);
    }
}
