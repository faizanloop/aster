# SPDX-License-Identifier: GPL-2.0-only
import aster
with aster.Canvas() as app:
    app.clear()
    app.text(30, 55, "Press Enter", font=aster.HEADING)
    app.present()
    while app.next_event().type != aster.KEY:
        pass
    n = int(input("Side length? "))
    app.clear()
    app.text(30, 55, "Volume " + str(n**3), font=aster.HEADING)
    app.present()
    while app.next_event().type != aster.KEY:
        pass
    print("Volume", n**3)
