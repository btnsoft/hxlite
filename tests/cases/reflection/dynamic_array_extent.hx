class Main {
    static function main() {
        var d:Dynamic = [1,2,3];
        d.length = 1;
        Sys.println(d);
        var fresh:Dynamic = [1];
        Reflect.setField(fresh,"length",4);
        Sys.println(fresh);
        d.length = 0;
        Sys.println(d);
    }
}
