class Main {
    static function main() {
        var b = new StringBuf();
        b.addSub("abcdef",1,-3);
        b.addSub("éäö",0,0);
        b.addSub("aüç",1);
        Sys.println(b.toString());
    }
}
