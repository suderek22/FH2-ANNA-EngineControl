#pragma once

#include <string>
#include <string_view>

namespace engine_control::cruise_hud {

inline bool patch_layout(std::string& xaml) {
    constexpr std::string_view anchor =
        R"(<ContentControl HorizontalAlignment="Center" VerticalAlignment="Center" Style="{StaticResource A_Style_ContentControl_Speedometer}"/>)";
    constexpr std::string_view badge = R"(
        <Grid x:Name="EngineControlCruiseBadge" Width="110" Height="25"
              IsHitTestVisible="False" Opacity="0">
            <Grid.Style>
                <Style TargetType="Grid">
                    <Setter Property="HorizontalAlignment" Value="Center"/>
                    <Setter Property="VerticalAlignment" Value="Center"/>
                    <Setter Property="Margin" Value="-166,-86,0,0"/>
                    <Style.Triggers>
                        <DataTrigger Binding="{Binding IsAnalog}" Value="True">
                            <Setter Property="Margin" Value="40,206,0,0"/>
                        </DataTrigger>
                    </Style.Triggers>
                </Style>
            </Grid.Style>
            <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
                <Grid Width="24" Height="24">
                    <Path Data="M13,3.8 C18.1,3.8 22.2,7.9 22.2,13 C22.2,18.1 18.1,22.2 13,22.2 C7.9,22.2 3.8,18.1 3.8,13 C3.8,7.9 7.9,3.8 13,3.8 Z M13,4 L13,5.7 M19.4,6.6 L18.2,7.8 M22,13 L20.3,13 M19.4,19.4 L18.2,18.2 M13,22 L13,20.3 M6.6,19.4 L7.8,18.2 M4,13 L5.7,13 M6.6,6.6 L7.8,7.8 M13,13 L9.3,9.3 M12.4,13 C12.4,12.2 13.6,12.2 13.6,13 C13.6,13.8 12.4,13.8 12.4,13 Z M1.3,1.3 L5.4,5.4 M2.8,5.4 L5.4,5.4 L5.4,2.8" Stroke="#FFD7DCDF" StrokeThickness="1.7" StrokeLineJoin="Round"/>
                    <Path x:Name="EngineControlCruiseLit" Data="M13,3.8 C18.1,3.8 22.2,7.9 22.2,13 C22.2,18.1 18.1,22.2 13,22.2 C7.9,22.2 3.8,18.1 3.8,13 C3.8,7.9 7.9,3.8 13,3.8 Z M13,4 L13,5.7 M19.4,6.6 L18.2,7.8 M22,13 L20.3,13 M19.4,19.4 L18.2,18.2 M13,22 L13,20.3 M6.6,19.4 L7.8,18.2 M4,13 L5.7,13 M6.6,6.6 L7.8,7.8 M13,13 L9.3,9.3 M12.4,13 C12.4,12.2 13.6,12.2 13.6,13 C13.6,13.8 12.4,13.8 12.4,13 Z M1.3,1.3 L5.4,5.4 M2.8,5.4 L5.4,5.4 L5.4,2.8" Stroke="#FF7EE3AE"
                          StrokeThickness="1.7" StrokeLineJoin="Round" Opacity="0"/>
                </Grid>
                <TextBlock x:Name="EngineControlCruiseSpeed" Margin="5,0,0,0"
                           FontSize="17" Foreground="White" VerticalAlignment="Center"/>
            </StackPanel>
        </Grid>)";
    const auto at = xaml.find(anchor);
    if (at == std::string::npos || xaml.find(anchor, at + anchor.size()) != std::string::npos ||
        xaml.find("EngineControlCruiseBadge") != std::string::npos) return false;
    xaml.insert(at + anchor.size(), badge);
    return true;
}

} // namespace engine_control::cruise_hud
