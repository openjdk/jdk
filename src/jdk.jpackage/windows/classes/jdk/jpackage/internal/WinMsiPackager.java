/*
 * Copyright (c) 2025, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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

package jdk.jpackage.internal;
import static jdk.jpackage.internal.util.function.ThrowingConsumer.toConsumer;

import java.io.IOException;
import java.io.UncheckedIOException;
import java.nio.file.FileSystems;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.PathMatcher;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.Set;
import java.util.function.Consumer;
import java.util.stream.Collectors;
import java.util.stream.Stream;
import javax.xml.parsers.DocumentBuilder;
import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.parsers.ParserConfigurationException;
import javax.xml.xpath.XPath;
import javax.xml.xpath.XPathConstants;
import javax.xml.xpath.XPathExpressionException;
import javax.xml.xpath.XPathFactory;
import jdk.jpackage.internal.model.AppImageLayout;
import jdk.jpackage.internal.model.RuntimeLayout;
import jdk.jpackage.internal.model.WinMsiPackage;
import org.w3c.dom.Document;
import org.w3c.dom.NodeList;
import org.xml.sax.SAXException;

/**
 * WinMsiPackager
 *
 * Produces .msi installer from application image. Uses WiX Toolkit to build
 * .msi installer.
 * <p>
 * Creates a number of source files with the description
 * of installer to be processed by WiX tools. Generated source files are stored
 * in "config" subdirectory next to "app" subdirectory in the root work
 * directory. The following WiX source files are generated:
 * <ul>
 * <li>main.wxs. Main source file with the installer description
 * <li>bundle.wxf. Source file with application and Java run-time directory tree
 * description.
 * <li>ui.wxf. Source file with UI description of the installer.
 * </ul>
 *
 * <p>
 * main.wxs file is a copy of main.wxs resource from
 * jdk.jpackage.internal.resources package. It is parametrized with the
 * following WiX variables:
 * <ul>
 * <li>JpAppName. Name of the application. Set to the value of --name command
 * line option
 * <li>JpAppVersion. Version of the application. Set to the value of
 * --app-version command line option
 * <li>JpAppVendor. Vendor of the application. Set to the value of --vendor
 * command line option
 * <li>JpAppDescription. Description of the application. Set to the value of
 * --description command line option
 * <li>JpProductCode. Set to product code UUID of the application. Derived from
 * the vendor, name and version of the application, and from the architecture
 * of the JDK running jpackage unless it is x64
 * <li>JpProductUpgradeCode. Set to upgrade code UUID of the application. Derived
 * from the vendor and name of the application if --win-upgrade-uuid command line
 * option is not specified. Otherwise this variable is set to the value of
 * --win-upgrade-uuid command line option
 * <li>JpAllowUpgrades. Set to "yes", but all that matters is it is defined.
 * <li>JpAllowDowngrades. Defined for application installers, and undefined for
 * Java runtime installers.
 * <li>JpConfigDir. Absolute path to the directory with generated WiX source
 * files.
 * <li>JpIsSystemWide. Set to "yes" if --win-per-user-install command line
 * option was not specified. Undefined otherwise
 * <li>JpAppSizeKb. Set to estimated size of the application in kilobytes
 * <li>JpHelpURL. Set to value of --win-help-url command line option if it
 * was specified. Undefined otherwise
 * <li>JpAboutURL. Set to value of --about-url command line option if it
 * was specified. Undefined otherwise
 * <li>JpUpdateURL. Set to value of --win-update-url command line option if it
 * was specified. Undefined otherwise
 * </ul>
 *
 * <p>
 * ui.wxf file is generated based on --license-file, --win-shortcut-prompt,
 * --win-dir-chooser command line options. It is parametrized with the following
 * WiX variables:
 * <ul>
 * <li>JpLicenseRtf. Set to the value of --license-file command line option.
 * Undefined if --license-file command line option was not specified
 * </ul>
 */
final class WinMsiPackager implements Consumer<PackagingPipeline.Builder> {

    WinMsiPackager(BuildEnv env, WinMsiPackage pkg, Path outputDir, WixToolset wixToolset) {
        this.pkg = Objects.requireNonNull(pkg);
        this.env = Objects.requireNonNull(env);
        this.outputDir = Objects.requireNonNull(outputDir);
        this.wixToolset = Objects.requireNonNull(wixToolset);

        wixFragments = Stream.of(
                Map.entry("bundle.wxf", new WixAppImageFragmentBuilder()),
                Map.entry("ui.wxf", new WixUiFragmentBuilder()),
                Map.entry("os-condition.wxf", OSVersionCondition.createWixFragmentBuilder())
        ).<WixFragmentBuilder>map(e -> {
            e.getValue().setOutputFileName(e.getKey());
            return e.getValue();
        }).toList();

        // Configure installer icon
        if (env.appImageLayout() instanceof RuntimeLayout runtimeLayout) {
            // Use icon from java launcher.
            // Assume java.exe exists in Java Runtime being packed.
            // Ignore custom icon if any as we don't want to copy anything in
            // Java Runtime image.
            installerIcon = runtimeLayout.runtimeDirectory().resolve(Path.of("bin", "java.exe")).toAbsolutePath();
        } else {
            installerIcon = env.asApplicationLayout().orElseThrow().launchersDirectory().resolve(
                    pkg.app().mainLauncher().orElseThrow().executableNameWithSuffix()).toAbsolutePath();
        }

        wixFragments.forEach(wixFragment -> wixFragment.setWixVersion(wixToolset.getVersion(),
                wixToolset.getType()));
    }

    WinMsiPackager(BuildEnv env, WinMsiPackage pkg, Path outputDir, WinSystemEnvironment sysEnv) {
        this(env, pkg, outputDir, sysEnv.wixToolset());
    }

    @Override
    public void accept(PackagingPipeline.Builder pipelineBuilder) {
        pipelineBuilder
                .task(PackagingPipeline.PackageTaskID.CREATE_CONFIG_FILES)
                        .action(this::prepareConfigFiles)
                        .add()
                .task(PackagingPipeline.PackageTaskID.CREATE_PACKAGE_FILE)
                        .action(this::buildPackage)
                        .add();
    }

    private void prepareConfigFiles() throws IOException {

        pkg.licenseFile().ifPresent(toConsumer(licenseFile -> {
            // need to copy license file to the working directory
            // and convert to rtf if needed
            Path destFile = env.configDir().resolve(licenseFile.getFileName());

            IOUtils.copyFile(licenseFile, destFile);

            RtfConverter.createSimple(licenseFile).ifPresent(toConsumer(rtfConverter -> {
                Log.trace("Convert a copy of the license file [%s] to RTF", licenseFile);
                destFile.toFile().setWritable(true);
                rtfConverter.convert(destFile);
            }));
        }));

        for (var wixFragment : wixFragments) {
            wixFragment.initFromParams(env, pkg);
            wixFragment.addFilesToConfigRoot();
        }

        final var msiOut = outputDir.resolve(pkg.packageFileNameWithSuffix());

        Log.progress(I18N.format("message.preparing-msi-config", msiOut.toAbsolutePath()));

        final var wixVars = createWixVars();

        final var wixObjDir = env.buildRoot().resolve("wixobj");

        final var configDir = env.configDir();

        final var wixPipelineBuilder = WixPipeline.build()
                .setWixObjDir(wixObjDir)
                .setWorkDir(env.appImageDir())
                .addSource(configDir.resolve("main.wxs"), wixVars);

        for (var wixFragment : wixFragments) {
            wixFragment.configureWixPipeline(wixPipelineBuilder);
        }

        switch (wixToolset.getType()) {
            case Wix3 -> {
                wixPipelineBuilder.addLightOptions("-sice:ICE27");

                // The Upgrade table deliberately removes installed products of the same version
                wixPipelineBuilder.addLightOptions("-sice:ICE61");

                if (!pkg.isSystemWideInstall()) {
                    wixPipelineBuilder.addLightOptions("-sice:ICE91");
                }
            }
            case Wix4 -> {
            }
            default -> {
                throw new IllegalArgumentException();
            }
        }

        var primaryWxlFiles = Stream.of("de", "en", "ja", "zh_CN").map(loc -> {
            return configDir.resolve("MsiInstallerStrings_" + loc + ".wxl");
        }).toList();

        var wixResources = new WixSourceConverter.ResourceGroup(wixToolset.getType());

        // Copy standard l10n files.
        for (var path : primaryWxlFiles) {
            var name = path.getFileName().toString();
            wixResources.addResource(env.createResource(name).setPublicName(name).setCategory(
                    I18N.getString("resource.wxl-file")), path);
        }

        wixResources.addResource(env.createResource("main.wxs").setPublicName("main.wxs").
                setCategory(I18N.getString("resource.main-wix-file")), configDir.resolve("main.wxs"));

        wixResources.addResource(env.createResource("overrides.wxi").setPublicName(
                "overrides.wxi").setCategory(I18N.getString("resource.overrides-wix-file")),
                configDir.resolve("overrides.wxi"));

        // Filter out custom l10n files that were already used to
        // override primary l10n files. Ignore case filename comparison,
        // both lists are expected to be short.
        List<Path> customWxlFiles = env.resourceDir()
                .map(WinMsiPackager::getWxlFilesFromDir)
                .orElseGet(Collections::emptyList)
                .stream()
                .filter(custom -> primaryWxlFiles.stream().noneMatch(primary ->
                        primary.getFileName().toString().equalsIgnoreCase(
                                custom.getFileName().toString())))
                .peek(custom -> Log.useResource(I18N.format(
                        "message.using-custom-resource", String.format("[%s]",
                                I18N.getString("resource.wxl-file")),
                        custom.getFileName()))).toList();

        // Copy custom l10n files.
        for (var path : customWxlFiles) {
            var name = path.getFileName().toString();
            wixResources.addResource(env.createResource(name).setPublicName(name).
                    setSourceOrder(OverridableResource.Source.ResourceDir).setCategory(I18N.
                    getString("resource.wxl-file")), configDir.resolve(name));
        }

        // Save all WiX resources into config dir.
        wixResources.saveResources();

        // All l10n files are supplied to WiX with "-loc", but only
        // Cultures from custom files and a single primary Culture are
        // included into "-cultures" list
        for (var wxl : primaryWxlFiles) {
            wixPipelineBuilder.addLightOptions("-loc", wxl.toString());
        }

        List<String> cultures = new ArrayList<>();
        for (var wxl : customWxlFiles) {
            wxl = configDir.resolve(wxl.getFileName());
            wixPipelineBuilder.addLightOptions("-loc", wxl.toString());
            cultures.add(getCultureFromWxlFile(wxl));
        }

        // Append a primary culture bases on runtime locale.
        final Path primaryWxlFile = configDir.resolve(
                I18N.getString("resource.wxl-file-name"));
        cultures.add(getCultureFromWxlFile(primaryWxlFile));

        // Build ordered list of unique cultures.
        Set<String> uniqueCultures = new LinkedHashSet<>();
        uniqueCultures.addAll(cultures);
        switch (wixToolset.getType()) {
            case Wix3 -> {
                wixPipelineBuilder.addLightOptions(uniqueCultures.stream().collect(Collectors.joining(";",
                        "-cultures:", "")));
            }
            case Wix4 -> {
                uniqueCultures.forEach(culture -> {
                    wixPipelineBuilder.addLightOptions("-culture", culture);
                });
            }
            default -> {
                throw new IllegalArgumentException();
            }
        }

        Files.createDirectories(wixObjDir);
        wixPipeline = wixPipelineBuilder.create(wixToolset);
    }

    private void buildPackage() throws IOException {
        final var msiOut = outputDir.resolve(pkg.packageFileNameWithSuffix());
        wixPipeline.buildMsi(msiOut.toAbsolutePath());
    }

    private WixVariables createWixVars() throws IOException {
        var wixVars = new WixVariables();

        wixVars.put("JpProductCode", pkg.productCode().toString());
        wixVars.put("JpProductUpgradeCode", pkg.upgradeCode().toString());

        wixVars.define("JpAllowUpgrades");
        if (!pkg.isRuntimeInstaller()) {
            wixVars.define("JpAllowDowngrades");
        }

        wixVars.put("JpAppName", pkg.packageName());
        wixVars.put("JpAppDescription", pkg.description());
        wixVars.put("JpAppVendor", pkg.app().vendor());
        wixVars.put("JpAppVersion", pkg.version());
        if (Files.exists(installerIcon)) {
            wixVars.put("JpIcon", installerIcon.toString());
        }

        pkg.helpURL().ifPresent(value -> {
            wixVars.put("JpHelpURL", value);
        });

        pkg.updateURL().ifPresent(value -> {
            wixVars.put("JpUpdateURL", value);
        });

        pkg.aboutURL().ifPresent(value -> {
            wixVars.put("JpAboutURL", value);
        });

        wixVars.put("JpAppSizeKb", Long.toString(AppImageLayout.toPathGroup(
                env.appImageLayout()).sizeInBytes() >> 10));

        wixVars.put("JpConfigDir", env.configDir().toAbsolutePath().toString());

        if (pkg.isSystemWideInstall()) {
            wixVars.define("JpIsSystemWide");
        }

        return wixVars;
    }

    private static List<Path> getWxlFilesFromDir(Path dir) {
        final String glob = "glob:**/*.wxl";
        final PathMatcher pathMatcher = FileSystems.getDefault().getPathMatcher(
                glob);

        try (var walk = Files.walk(dir, 1)) {
            return walk
                    .filter(Files::isReadable)
                    .filter(pathMatcher::matches)
                    .sorted((a, b) -> a.getFileName().toString().compareToIgnoreCase(b.getFileName().toString()))
                    .toList();
        } catch (IOException ex) {
            throw new UncheckedIOException(ex);
        }
    }

    private static String getCultureFromWxlFile(Path wxlPath) {
        try {
            DocumentBuilderFactory factory = DocumentBuilderFactory.newInstance();
            factory.setNamespaceAware(false);
            DocumentBuilder builder = factory.newDocumentBuilder();

            Document doc = builder.parse(wxlPath.toFile());

            XPath xPath = XPathFactory.newInstance().newXPath();
            NodeList nodes = (NodeList) xPath.evaluate(
                    "//WixLocalization/@Culture", doc, XPathConstants.NODESET);
            if (nodes.getLength() != 1) {
                throw new RuntimeException(I18N.format(
                        "error.extract-culture-from-wix-l10n-file",
                        wxlPath.toAbsolutePath().normalize()));
            }

            return nodes.item(0).getNodeValue();
        } catch (XPathExpressionException | ParserConfigurationException | SAXException ex) {
            throw new RuntimeException(I18N.format(
                    "error.read-wix-l10n-file", wxlPath.toAbsolutePath().normalize()), ex);
        } catch (IOException ex) {
            throw new UncheckedIOException(ex);
        }
    }

    private final WinMsiPackage pkg;
    private final BuildEnv env;
    private final Path outputDir;
    private final WixToolset wixToolset;
    private final List<WixFragmentBuilder> wixFragments;
    private final Path installerIcon;
    private WixPipeline wixPipeline;
}
