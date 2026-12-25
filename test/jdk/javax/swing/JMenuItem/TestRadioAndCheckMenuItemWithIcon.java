/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 */

/*
 * @test id=default
 * @bug 8348760 8370945 8400317
 * @summary Verify if RadioButtonMenuItem bullet and
 *          JCheckboxMenuItem checkmark is shown if
 *          JRadioButtonMenuItem and JCheckboxMenuItem
 *          is rendered with ImageIcon in WindowsLookAndFeel
 * @requires (os.family != "mac")
 * @library /java/awt/regtesthelpers
 * @build PassFailJFrame
 * @run main/manual TestRadioAndCheckMenuItemWithIcon system
 */

/*
 * @test id=metal
 * @bug 8348760 8370945
 * @summary Verify if RadioButtonMenuItem bullet and
 *          JCheckboxMenuItem checkmark is shown if
 *          JRadioButtonMenuItem and JCheckboxMenuItem
 *          is rendered with ImageIcon in WindowsLookAndFeel
 * @library /java/awt/regtesthelpers
 * @build PassFailJFrame
 * @run main/manual TestRadioAndCheckMenuItemWithIcon metal
 */

/*
 * @test id=nimbus
 * @bug 8348760 8370945
 * @summary Verify if RadioButtonMenuItem bullet and
 *          JCheckboxMenuItem checkmark is shown if
 *          JRadioButtonMenuItem and JCheckboxMenuItem
 *          is rendered with ImageIcon in WindowsLookAndFeel
 * @library /java/awt/regtesthelpers
 * @build PassFailJFrame
 * @run main/manual TestRadioAndCheckMenuItemWithIcon nimbus
 */


import java.awt.Color;
import java.awt.Component;
import java.awt.Graphics;
import java.awt.GridLayout;
import java.awt.event.ActionEvent;
import java.awt.event.ItemEvent;
import java.awt.event.KeyEvent;
import java.awt.event.MouseEvent;
import java.util.Arrays;
import java.awt.image.BufferedImage;

import javax.swing.AbstractButton;
import javax.swing.BorderFactory;
import javax.swing.ButtonGroup;
import javax.swing.ImageIcon;
import javax.swing.JCheckBoxMenuItem;
import javax.swing.JFrame;
import javax.swing.JLabel;
import javax.swing.JMenu;
import javax.swing.JMenuBar;
import javax.swing.JMenuItem;
import javax.swing.JPanel;
import javax.swing.MenuElement;
import javax.swing.MenuSelectionManager;
import javax.swing.event.ChangeListener;
import javax.swing.JRadioButtonMenuItem;
import javax.swing.KeyStroke;
import javax.swing.SwingUtilities;
import javax.swing.UIManager;

public class TestRadioAndCheckMenuItemWithIcon {

    private static final String INSTRUCTIONS1 = """
        <ul>
            <li>
               A window is displayed with three menus on the menu bar.
               They are "Menu", "Menu2", and "Embedded Menu".
            </li>
            <br>
            <li>
                Clicking on the "Menu" will show
                a JRadioButtonMenuItem group with 3 radiobutton menuitems
                and a JCheckBoxMenuItem group with 3 checkbox menuitems
                and 2 JMenuItems.
            </li>
            <br>
            <li>
                First radiobutton menuitem is selected with image icon of a red square.
                <br>Second radiobutton menuitem is unselected with image icon.
                <br>Third radiobutton menuItem is unselected without image icon.
                <br>
                <br>First checkbox menuitem is selected with image icon.
                <br>Second checkbox menuitem is unselected with image icon.
                <br>Third checkbox menuItem is unselected without image icon.
            </li>
            <br>
            <li>
                <b>Verify that for
                <br>first JRadioButtonMenuItem with image icon,
                a bullet is shown alongside the image icon and
                <br>for first JCheckBoxMenuItem with image icon
                a checkmark is shown alongside the image icon.
                <br>
                Also, verify the JMenuItem "MenuItem2" red square image icon location.
                <br>The red square images are not all the same size but
                their left edges should  all be aligned.
            </li>
            <br>
            <li>
                If bullet and checkmark is shown in "Menu"
                and "MenuItem2" image icon location is aligned, test passes else fails.
            </li>
            <br>
            <li>
                Clicking on the "Menu2" will show
                <br>2 JMenuitems with only text
                <br>1 JMenuItem with an image icon
                <br>1 JCheckBoxMenuItem menuitem with selected check mark
                <br>1 JRadioButtonMenuItem with a radio bullet
                <br>
            </li>
        </ul>
        """;

    private static final String INSTRUCTIONS2 = """
        <ul>
           <li>
                <b>The check mark and radio bullet should all be rendered in the 1st column
                <br>and red square image should be rendered in 2nd column
                <br>and the menu text of all the menuitems should be aligned.
            <li>
                If bullet and checkmark is shown in "Menu"
                and "MenuItem2" image icon location and
                and "Menu2" rendering is as described, test passes else fails.
            </li>
        </ul>
        """;

    private static final String INSTRUCTIONS3 = """
        <ul>
           <li>
                <b>The red square image, check mark and radio bullet
                   should all be rendered in the 1st column
                <br>and the menu text of all the menuitems should be aligned.
            <li>
                If bullet and checkmark is shown in "Menu"
                and "MenuItem2" image icon location and
                and "Menu2" rendering is as described, test passes else fails.
            </li>
        </ul>
        """;


    private static final String EMBEDDED_INSTRUCTIONS = """
        <p><b>Menu items embedded in a panel:</b></p>
        <ul>
            <li>Click "Embedded Menu" on the menu bar to open a popup containing
                three radio menu items directly
                inside a panel. Each has a red square image.</li>
            <li>The first item is initially selected. Verify that its radio
                bullet is visible alongside the image, without overlap.</li>
            <li>Click each embedded item. Verify that the selection label
                changes, only one item remains selected, and the selected
                item's bullet stays visible beside its image.</li>
            <li>Fail the test if the bullet is hidden by the image or the
                image overlaps the text, even if the popup menus look correct.</li>
        </ul>
        """;

    private static volatile String lafName;

    private static String getLafClassName(String lafKey) {
        final String lafClassName;
        switch (lafKey) {
            case "metal" -> lafClassName = UIManager.getCrossPlatformLookAndFeelClassName();
            case "system" -> lafClassName = UIManager.getSystemLookAndFeelClassName();
            case "nimbus" -> lafClassName = "javax.swing.plaf.nimbus.NimbusLookAndFeel";
            default -> throw new IllegalArgumentException("Unsupported Look-and-Feel keyword: " + lafKey);
        }
        return lafClassName;
    }

    public static void main(String[] args) throws Exception {
        if (args.length < 1) {
            throw new IllegalArgumentException("Look-and-Feel keyword is required");
        }

        final String lafClassName = getLafClassName(args[0]);
        SwingUtilities.invokeAndWait(() -> {
            try {
                UIManager.setLookAndFeel(lafClassName);
                lafName = UIManager.getLookAndFeel().getName();
            } catch (Exception e) {
                throw new RuntimeException(e);
            }
        });

        System.out.println("Test for LookAndFeel " + lafClassName);
        String instructions = null;
        int colWidth = 60;
        if (lafName.equals("Windows")) {
            instructions = INSTRUCTIONS1 + INSTRUCTIONS3 + EMBEDDED_INSTRUCTIONS;
        } else {
            instructions = INSTRUCTIONS1 + INSTRUCTIONS2 + EMBEDDED_INSTRUCTIONS;
        }
        PassFailJFrame.builder()
                .title("JRadioButtonMenuItem Instructions")
                .instructions("<html>\n" +
                              "<p><b>Look and Feel:</b> " +
                              lafName + "</p>\n" +
                              instructions + "</html>")
                .columns(colWidth)
                .rows(35)
                .testUI(TestRadioAndCheckMenuItemWithIcon::doTest)
                .build()
                .awaitAndCheck();
    }

    public static JFrame doTest() {
        BufferedImage img = new BufferedImage(16, 16, BufferedImage.TYPE_INT_ARGB);
        Graphics g = img.getGraphics();
        g.setColor(Color.red);
        g.fillRect(0, 0, img.getWidth(), img.getHeight());
        g.dispose();

        BufferedImage img2 = new BufferedImage(64, 64, BufferedImage.TYPE_INT_ARGB);
        Graphics g2 = img2.getGraphics();
        g2.setColor(Color.red);
        g2.fillRect(0, 0, img2.getWidth(), img2.getHeight());
        g2.dispose();

        JFrame frame = new JFrame("RadioButtonWithImageIcon");
        ImageIcon imageIcon1 = new ImageIcon(img);
        ImageIcon imageIcon2 = new ImageIcon(img2);
        AbstractButton button1;
        JRadioButtonMenuItem m1 = new JRadioButtonMenuItem("JRadioButtonMenuItem 1",
                imageIcon1);
        m1.setAccelerator(KeyStroke.getKeyStroke(KeyEvent.VK_F4, ActionEvent.ALT_MASK|ActionEvent.CTRL_MASK|ActionEvent.SHIFT_MASK));
        button1 = m1;
        button1.setSelected(true);
        AbstractButton button2 = new JRadioButtonMenuItem("JRadioButtonMenuItem 2", imageIcon2);
        AbstractButton button3 = new JRadioButtonMenuItem("JRadioButtonMenuItem 3");

        ButtonGroup buttonGroup = new ButtonGroup();
        buttonGroup.add(button1);
        buttonGroup.add(button2);
        buttonGroup.add(button3);

        AbstractButton check1 = new JCheckBoxMenuItem("JCheckBoxMenuItem 1",
                imageIcon1);
        check1.setSelected(true);
        AbstractButton check2 = new JCheckBoxMenuItem("JCheckBoxMenuItem 2", imageIcon1);
        JCheckBoxMenuItem c3;
        AbstractButton check3 = c3 = new JCheckBoxMenuItem("JCheckBoxMenuItem 3");
        c3.setAccelerator(KeyStroke.getKeyStroke(KeyEvent.VK_F5, ActionEvent.ALT_MASK|ActionEvent.CTRL_MASK|ActionEvent.SHIFT_MASK));

        JMenu topLevel = new JMenu("Menu");

        topLevel.add(button1);
        topLevel.add(button2);
        topLevel.add(button3);

        topLevel.addSeparator();

        topLevel.add(check1);
        topLevel.add(check2);
        topLevel.add(check3);

        AbstractButton menuitem1 = new JMenuItem("MenuItem1");
        AbstractButton menuitem2 = new JMenuItem("MenuItem2", imageIcon1);
        topLevel.addSeparator();
        topLevel.add(menuitem1);
        topLevel.add(menuitem2);

        JMenuBar menuBar = new JMenuBar();
        menuBar.add(topLevel);
        JMenu menu2 = new JMenu("Menu2");
        JMenuItem menuItem1 = new JMenuItem("text-only menu item1");
        JMenuItem menuItem2 = new JMenuItem("text-only menu item2");
        JMenuItem menuItem3 = new JMenuItem("text-only menu item2", imageIcon1);
        JCheckBoxMenuItem cbMenuItem = new JCheckBoxMenuItem("text-check menu item4");
        cbMenuItem.setSelected(true);
        JRadioButtonMenuItem radioMenuItem = new JRadioButtonMenuItem("text-radio menu item5");
        radioMenuItem.setSelected(true);
        menu2.add(menuItem1);
        menu2.add(menuItem2);
        menu2.add(menuItem3);
        menu2.add(cbMenuItem);
        menu2.add(radioMenuItem);
        menuBar.add(menu2);

        JPanel embeddedPanel = new EmbeddedMenuPanel();
        embeddedPanel.setBorder(BorderFactory.createTitledBorder(
                "Radio menu items in JPanel"));
        JLabel selectedItem = new JLabel();
        ButtonGroup embeddedGroup = new ButtonGroup();
        for (int i = 1; i <= 3; i++) {
            JRadioButtonMenuItem item = new JRadioButtonMenuItem(
                    "Embedded radio " + i, imageIcon1);
            embeddedGroup.add(item);
            embeddedPanel.add(item);
            item.addItemListener(event -> {
                if (event.getStateChange() == ItemEvent.SELECTED) {
                    selectedItem.setText("Selected: " + item.getText());
                }
            });
            if (i == 1) {
                item.setSelected(true);
            }
        }
        embeddedPanel.add(selectedItem);
        JMenu embeddedMenu = new JMenu("Embedded Menu");
        embeddedMenu.add(embeddedPanel);
        menuBar.add(embeddedMenu);

        frame.setJMenuBar(menuBar);
        frame.setSize(300, 300);
        return frame;

    }

    private static final class EmbeddedMenuPanel extends JPanel
            implements MenuElement {
        private final MenuSelectionManager manager =
                MenuSelectionManager.defaultManager();
        private final ChangeListener selectionListener = event -> {
            MenuElement[] path = manager.getSelectedPath();
            if (path.length > 0
                    && path[path.length - 1].getComponent() == getParent()) {
                MenuElement[] extended = Arrays.copyOf(path, path.length + 1);
                extended[path.length] = this;
                manager.setSelectedPath(extended);
            }
        };

        EmbeddedMenuPanel() {
            super(new GridLayout(0, 1));
        }

        @Override
        public void addNotify() {
            super.addNotify();
            manager.addChangeListener(selectionListener);
        }

        @Override
        public void removeNotify() {
            manager.removeChangeListener(selectionListener);
            super.removeNotify();
        }

        @Override
        public MenuElement[] getSubElements() {
            return Arrays.stream(getComponents())
                    .filter(MenuElement.class::isInstance)
                    .map(MenuElement.class::cast)
                    .toArray(MenuElement[]::new);
        }

        @Override
        public Component getComponent() {
            return this;
        }

        @Override
        public void menuSelectionChanged(boolean included) {
        }

        @Override
        public void processMouseEvent(MouseEvent event, MenuElement[] path,
                                      MenuSelectionManager manager) {
        }

        @Override
        public void processKeyEvent(KeyEvent event, MenuElement[] path,
                                    MenuSelectionManager manager) {
        }
    }
}
