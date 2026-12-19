// SPDX-License-Identifier: GPL-2.0-only
import aster.Canvas;
class Studio {
    public static void main(String[] args) throws Exception{
        Canvas c = new Canvas();
        c.clear(0xe1edff);
        c.rect(28,22,424,228,0xffffff);
        c.circle(75,66,22,0x1b4edc);
        int n = Integer.parseInt(args[0]);
        c.text(115,58,"Squared " + n*n,0x12213a,Canvas.HEADING);
        c.present();
        while(c.nextEvent() != Canvas.KEY){}
        System.out.println("Java key " + c.key);
        c.close();
    }
}
