class Main {
    static function main() {
        var top:Int = 2147483647;
        var shift:Int = 32;
        var x = 0;
        Sys.println(top + 1);
        Sys.println(1 << shift);
        Sys.println(-5 % 3);
        Sys.println(7 / 2);
        Sys.println("A😃".length);
        Sys.println("A😃".charCodeAt(1));
        Sys.println(4 * 7 % 3);
        Sys.println(8 | 6 & 3);
        Sys.println('value=${1+2}');
        Sys.println("value=${1+2}");
        Sys.println(-1 >>> 1);
        Sys.println(5 % x);
    }
}
